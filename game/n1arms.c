/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - open reimplementation of N.I.C.E. 2
 * Ball bearings and the crash barrier deflector of N.I.C.E. 1 (its manual, "For Tough Guys"), an own addition: N2's
 * engine knows 22 items and stays as it is, these two work around it, after each of its steps. Everything a race depends
 * on lies in the engine's memory (N2_OWN + 0x800), so that going back over the LAN and every computer come out the same. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "n1arms.h"
#include "../engine/world.h"

#define AT           (N2_OWN + 0x800u)
#define ON           AT                                  /* i32: this race has them */
#define CAR_AT(c)    (AT + 0x20u + 0x20u * (uint32_t)(c))   /* i32 chosen, balls, deflector; f32 the computer's next chance, the glance going on, sliding */
#define PATCH(i)     (AT + 0x300u + 0x1cu * (uint32_t)(i))  /* f32 x, y, z, seconds left; i32 who; f32 way x, z */
#define CARS_MAX     8
#define G_TIME       0x4d4048u                           /* race time */
#define G_MODE       0x4ab894u
#define G_OPTIONS    0x4d3e3cu
#define DRV_SLOTS    0x4c5bc2u                           /* i16 per slot: -1 none, driver * 372 + slot * 8 */
#define BALLS        5                                   /* loads, as in N1 */
#define LIFE         20.0f                               /* seconds on the road, as in N1 (its race frame) */
#define SLIP         1.0f                                /* seconds a car slides after it touched them, as in N1 */
#define ACROSS       74.0f                               /* a load's half size across and along the way: N1's patch
                                                            (Objects\\kucheln.TBO, 1768 x 1117 N1 units) */
#define ALONG        46.0f
#define BEHIND       70.0f                               /* where its middle falls, behind the car's (a car is about 40 long) */
#define SLIDE        0.25f                               /* what the tyres can still do on them */
#define KNOCK        2.0f                                /* a change of velocity in one step that is no tyre's (0.1 units/s) */
#define GLANCE       0.92f                               /* the speed kept when the deflector turns a car */
#define SCRAPE       0.5f                                /* seconds of one glance: the hits in it count once */

static int g_ncars;
static float g_vel[CARS_MAX][3], g_damage[CARS_MAX][12];

static uint32_t car_of(int c) { return CARS + CAR_SIZE * (uint32_t)c; }
static float rf(uint32_t a) { return (float)n2_f32(a); }

void n1arms_start(int ncars, int on, unsigned seed)
{
    int c, i;
    g_ncars = ncars < CARS_MAX ? ncars : CARS_MAX;
    n2_put_u32(ON, (uint32_t)(on != 0));
    for (c = 0; c < CARS_MAX; c++) {
        n2_put_u32(CAR_AT(c), 0), n2_put_u32(CAR_AT(c) + 4, (uint32_t)(on && c < g_ncars ? BALLS : -1));
        n2_put_u32(CAR_AT(c) + 8, (uint32_t)(on && c < g_ncars ? 5 + (int)((seed >> (c * 3)) % 6u) : 0)), n2_put_f32(CAR_AT(c) + 12, 3.0f + (float)(c * 7 % 10)), n2_put_f32(CAR_AT(c) + 16, 0), n2_put_f32(CAR_AT(c) + 20, 0);   /* not all at once */
    }
    for (i = 0; i < N1_PATCHES; i++)
        n2_put_f32(PATCH(i) + 12, 0);
}

static int ready(int c)                                  /* weapons may be used, as the engine's controls ask (0x4448..) */
{
    uint32_t car = car_of(c);
    return n2_u32(ON) && (n2_u32(G_OPTIONS) & 0x40) && n2_f32(G_TIME) > (n2_i32(G_MODE) == 4 ? 8.0 : 15.0) && n2_i16(car + 0x3dc) > 0;
}

static int owned(int c, int j) { return n2_i16(DRV_SLOTS + 372u * (uint32_t)n2_i32(car_of(c)) + 8u * (uint32_t)j) >= 0; }

static int wraps(int c, int dir)                         /* would the engine's next item (0x42..) come round to the start? */
{
    int j = n2_i16(car_of(c) + 0x3da), k;
    if (j < 0)
        return 1;
    for (k = 1; k <= 22; k++) {
        int n = j + dir * k;
        if (n >= 22 || n < 0)
            return 1;
        if (owned(c, n))
            return 0;
    }
    return 1;
}

static void drop(int c)
{
    uint32_t car = car_of(c);
    float fx = rf(car + 4 * (ROT + 2)), fz = rf(car + 4 * (ROT + 8)), l = sqrtf(fx * fx + fz * fz);
    int i, best = 0;
    for (i = 0; i < N1_PATCHES; i++)                     /* a free place, else the oldest */
        if (rf(PATCH(i) + 12) < rf(PATCH(best) + 12))
            best = i;
    if (l > 0)
        fx /= l, fz /= l;
    n2_put_f32(PATCH(best), rf(car + 4 * POS) - fx * BEHIND), n2_put_f32(PATCH(best) + 4, rf(car + 4 * (POS + 1)));
    n2_put_f32(PATCH(best) + 8, rf(car + 4 * (POS + 2)) - fz * BEHIND), n2_put_f32(PATCH(best) + 12, LIFE), n2_put_u32(PATCH(best) + 16, (uint32_t)c);
    n2_put_f32(PATCH(best) + 20, fx), n2_put_f32(PATCH(best) + 24, fz);
    n2_put_u32(CAR_AT(c) + 4, n2_u32(CAR_AT(c) + 4) - 1);
}

/* chosen like the engine's items: "next" and "last" (0x20, 0x40) come to the ball bearings after the last item and leave
 * them to the first; while they are chosen, "fire" (0x10) drops a load and the engine does not see it */
void n1arms_input(int c, int *keys, int *changed)
{
    int pressed = *keys & *changed, chosen;
    if (c < 0 || c >= g_ncars || !n2_u32(ON))
        return;
    chosen = n2_i32(CAR_AT(c)) != 0;
    if (n2_i32(CAR_AT(c) + 4) <= 0) {
        if (chosen)
            n2_put_u32(CAR_AT(c), 0);
        return;
    }
    if (chosen) {
        if (pressed & 0x10 && ready(c))
            drop(c);
        *keys &= ~0x10, *changed &= ~0x10;
        if (pressed & 0x60)
            n2_put_u32(CAR_AT(c), 0);
    } else if (pressed & 0x60 && n2_u32(G_OPTIONS) & 0x40 && wraps(c, pressed & 0x20 ? 1 : -1)) {
        n2_put_u32(CAR_AT(c), 1);
        *changed &= ~0x60;
    }
}

void n1arms_before(void)
{
    int c, k;
    if (!n2_u32(ON))
        return;
    for (c = 0; c < g_ncars; c++) {
        for (k = 0; k < 3; k++)
            g_vel[c][k] = rf(car_of(c) + 4 * (VEL + (unsigned)k));
        for (k = 0; k < 12; k++)
            g_damage[c][k] = rf(car_of(c) + 0x514 + 4 * (unsigned)k);
    }
}

static int alone(int c, float reach)                     /* no other car near: what hit it was no car */
{
    int o;
    for (o = 0; o < g_ncars; o++) {
        float d[3];
        int k;
        for (k = 0; k < 3; k++)
            d[k] = rf(car_of(o) + 4 * (POS + (unsigned)k)) - rf(car_of(c) + 4 * (POS + (unsigned)k));
        if (o != c && d[0] * d[0] + d[1] * d[1] + d[2] * d[2] < reach * reach)
            return 0;
    }
    return 1;
}

static int on_balls(int c)
{
    uint32_t car = car_of(c);
    int i;
    for (i = 0; i < N1_PATCHES; i++) {
        float dx = rf(car + 4 * POS) - rf(PATCH(i)), dy = rf(car + 4 * (POS + 1)) - rf(PATCH(i) + 4), dz = rf(car + 4 * (POS + 2)) - rf(PATCH(i) + 8);
        float fx = rf(PATCH(i) + 20), fz = rf(PATCH(i) + 24), along = (dx * fx + dz * fz) / ALONG, across = (dx * fz - dz * fx) / ACROSS;
        if (rf(PATCH(i) + 12) > 0 && along * along + across * across < 1 && fabsf(dy) < 15)
            return 1;
    }
    return 0;
}

static void computer(int c, float dt)                    /* a computer driver drops a load on one close behind */
{
    uint32_t car = car_of(c);
    int seg = n2_i32(car + 4 * 0x3b), o, n = n2_i32(ROAD_COUNT);
    float wait;
    if (n2_person(c) || n2_i32(CAR_AT(c) + 4) <= 0 || !ready(c) || n <= 0)
        return;
    wait = rf(CAR_AT(c) + 12) - dt;                      /* counts from when weapons work */
    n2_put_f32(CAR_AT(c) + 12, wait > 0 ? wait : 0);
    if (wait > 0)
        return;
    for (o = 0; o < g_ncars; o++) {
        int back = ((seg - n2_i32(car_of(o) + 4 * 0x3b)) % n + n) % n;
        if (o != c && back >= 1 && back <= 4) {
            drop(c), n2_put_f32(CAR_AT(c) + 12, 4.0f);
            return;
        }
    }
}

void n1arms_after(float dt)
{
    int c, i, k;
    if (!n2_u32(ON))
        return;
    for (i = 0; i < N1_PATCHES; i++)
        if (rf(PATCH(i) + 12) > 0)
            n2_put_f32(PATCH(i) + 12, rf(PATCH(i) + 12) - dt);
    for (c = 0; c < g_ncars; c++) {
        uint32_t car = car_of(c);
        float v[3], d[3], kick;
        int ground = (n2_u32(car + 4 * FLAGS) & 0xf) != 0;
        computer(c, dt);
        if (rf(CAR_AT(c) + 16) > 0)
            n2_put_f32(CAR_AT(c) + 16, rf(CAR_AT(c) + 16) - dt);
        for (k = 0; k < 3; k++)
            v[k] = rf(car + 4 * (VEL + (unsigned)k)), d[k] = v[k] - g_vel[c][k];
        kick = sqrtf(d[0] * d[0] + d[2] * d[2]);
        if (ground && kick < KNOCK && on_balls(c))
            n2_put_f32(CAR_AT(c) + 20, SLIP);
        if (rf(CAR_AT(c) + 20) > 0)
            n2_put_f32(CAR_AT(c) + 20, rf(CAR_AT(c) + 20) - dt);
        if (ground && kick < KNOCK && rf(CAR_AT(c) + 20) > 0) {     /* the tyres hold only a part */
            n2_put_f32(car + 4 * VEL, g_vel[c][0] + d[0] * SLIDE);
            n2_put_f32(car + 4 * (VEL + 2), g_vel[c][2] + d[2] * SLIDE);
            continue;
        }
        if (kick >= KNOCK && (n2_i32(CAR_AT(c) + 8) > 0 || rf(CAR_AT(c) + 16) > 0) && alone(c, 60)) {
            int seg = n2_i32(car + 4 * 0x3b);
            uint32_t p = n2_u32(ROAD_BASE) + ROAD_SIZE * (uint32_t)(seg >= 0 && seg < n2_i32(ROAD_COUNT) ? seg : 0);
            float fx = rf(p + 0x14), fz = rf(p + 0x2c), l = sqrtf(fx * fx + fz * fz), s = sqrtf(g_vel[c][0] * g_vel[c][0] + g_vel[c][2] * g_vel[c][2]);
            if (l <= 0 || s < 20 || rf(p + 0x1c) < 0.8f)  /* slow: it simply hit something; steep: a ramp or a loop */
                continue;
            fx /= l, fz /= l;
            if (g_vel[c][0] * fx + g_vel[c][2] * fz < 0)  /* it drives the other way round */
                fx = -fx, fz = -fz;
            if ((d[0] * fx + d[2] * fz) / kick < -0.8f)   /* head on: no glancing off */
                continue;
            n2_put_f32(car + 4 * VEL, fx * s * GLANCE), n2_put_f32(car + 4 * (VEL + 2), fz * s * GLANCE);
            n2_put_f32(car + 4 * 0x49, 0);
            for (k = 0; k < 12; k++)
                n2_put_f32(car + 0x514 + 4 * (unsigned)k, g_damage[c][k]);
            if (rf(CAR_AT(c) + 16) <= 0)                 /* a new glance: one of its hits */
                n2_put_u32(CAR_AT(c) + 8, n2_u32(CAR_AT(c) + 8) - 1);
            n2_put_f32(CAR_AT(c) + 16, SCRAPE);
        }
    }
}

int n1arms_balls(int c) { return n2_base && c >= 0 && c < CARS_MAX ? n2_i32(CAR_AT(c) + 4) : -1; }
int n1arms_chosen(int c) { return n2_base && c >= 0 && c < CARS_MAX && n2_u32(ON) && n2_i32(CAR_AT(c)) != 0; }
int n1arms_deflector(int c) { return n2_base && c >= 0 && c < CARS_MAX && n2_u32(ON) ? n2_i32(CAR_AT(c) + 8) : 0; }

int n1arms_patch(int i, float pos[3], float way[2], float *size)
{
    float left;
    if (!n2_base || !n2_u32(ON) || i < 0 || i >= N1_PATCHES || (left = rf(PATCH(i) + 12)) <= 0)
        return 0;
    pos[0] = rf(PATCH(i)), pos[1] = rf(PATCH(i) + 4), pos[2] = rf(PATCH(i) + 8), way[0] = rf(PATCH(i) + 20), way[1] = rf(PATCH(i) + 24);
    *size = left > 2 ? 1 : left / 2;
    return 1;
}
