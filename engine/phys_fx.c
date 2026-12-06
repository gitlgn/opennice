/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - effects of the physics step outside the physics state: sound,
 * force feedback, replay recorder, network messages and the skid-mark hand-over
 * to the renderer. Each is the sequence of calls the original makes at that
 * point, with the same arguments, through n2_fx (hook: the game's functions;
 * test build: a log compared with the original in tools/cport.py fxcheck).
 */
#include <math.h>
#include "physics.h"

#define FX_CAR      0x4af498u   /* car whose impacts make sounds (camera car) */
#define SND_SLOT    0x452580u   /* (kind, 0, 2) -> voice or < 0 */
#define SND_PLAY    0x452540u   /* (kind, 0, 1, vol) -> voice or < 0 */
#define SND_POS     0x452b70u   /* (voice, x, y, z, 0, 0, 0) */
#define SND_RANGE   0x4527b0u   /* (voice, dist) */
#define SND_VOL     0x452800u   /* (voice, vol) */
#define SND_PAN     0x452890u   /* (voice, pan) */
#define G_SND_VOL   0x4c16f8u   /* f32 effect volume */
#define REPLAY_EVT  0x43b610u   /* (kind, x, y, z, dist, vol) replay event */
#define NET_EVT     0x44bf30u   /* (kind, vol, car, 0) network message */
#define NET_ITEM    0x44c0b0u   /* (v, 5) */
#define NET_SKID    0x44cd60u   /* (quad, 0) */
#define REPLAY_SKID 0x43b820u   /* (quad) */
#define REPLAY_PART 0x43b8d0u   /* (particle) */
#define FORCE_FB    0x448c90u   /* (x, y) */

static uint32_t fb(double x)
{
    float f = (float)x;
    uint32_t u;
    memcpy(&u, &f, 4);
    return u;
}

static uint32_t fx_n(uint32_t fn, int n, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3,
                     uint32_t a4, uint32_t a5, uint32_t a6)
{
    uint32_t a[7];
    a[0] = a0; a[1] = a1; a[2] = a2; a[3] = a3; a[4] = a4; a[5] = a5; a[6] = a6;
    return n2_fx(fn, n, a);
}

/* sound at pos with distance dist and volume vol, as 0x435527..0x4355ba and
 * 0x439819..0x439868 (car_hit: no range call) */
static void hit_sound(int kind, const double pos[3], double vol, int range)
{
    int32_t v = (int32_t)fx_n(SND_SLOT, 3, (uint32_t)kind, 0, 2, 0, 0, 0, 0);
    uint32_t x = fb(pos[0]), y = fb(pos[1]), z = fb(pos[2]);
    if (v >= 0) {
        fx_n(SND_POS, 7, (uint32_t)v, x, y, z, 0, 0, 0);
        if (range)
            fx_n(SND_RANGE, 2, (uint32_t)v, fb(40.0), 0, 0, 0, 0, 0);
        fx_n(SND_VOL, 2, (uint32_t)v, fb(vol * n2_f32(G_SND_VOL)), 0, 0, 0, 0, 0);
    }
    fx_n(REPLAY_EVT, 6, (uint32_t)kind, x, y, z, fb(40.0), fb(vol), 0);
}

/* 0x4354b1..0x4355ba: body point hits the ground hard (camera car only) */
void n2_fx_impact(const double pos[3], double vol)
{
    hit_sound(2, pos, vol, 1);
}

/* 0x439764..0x439868: car-car hit, sound in the middle of the two cars */
void n2_fx_car_hit(uint32_t car, uint32_t o, double dv1, double dv2)
{
    int fx = n2_i32(FX_CAR), k;
    double vol, pos[3];
    if (n2_i32(car) != fx && n2_i32(o) != fx && n2_i16(0x52ae00) != 3)
        return;
    vol = F(F(fabs(dv1) + fabs(dv2)) / n2_f64(0x469030));
    for (k = 0; k < 3; k++)
        pos[k] = F((n2_f32(car + 4u * (POS + k)) + n2_f32(o + 4u * (POS + k))) * n2_f64(0x468ff8));
    if (vol > n2_f64(0x469038))
        vol = 1.0;
    hit_sound(1, pos, vol, 0);
}

/* 0x4383ac..0x438434: track item (kind != 0) hit by wheel w */
void n2_fx_item_hit(uint32_t car, int w, const double pos[3])
{
    int me = n2_i32(car);
    if (me == n2_i32(FX_CAR)) {
        int32_t v = (int32_t)fx_n(SND_PLAY, 4, 6, 0, 1, fb(1.0), 0, 0, 0);
        if (v >= 0)
            fx_n(SND_PAN, 2, (uint32_t)v, fb((w & 1) ? 0.8 : -0.8), 0, 0, 0, 0, 0);
    } else {
        fx_n(SND_PLAY, 4, 6, 0, 1, fb(0.5), 0, 0, 0);
    }
    fx_n(NET_EVT, 4, 6, fb(1.0), (uint32_t)me, 0, 0, 0, 0);
    fx_n(REPLAY_EVT, 6, 6, fb(pos[0]), fb(pos[1]), fb(pos[2]), fb(60.0), fb(1.0), 0);
}

/* 0x4384cf: item kind 0 with a network id */
void n2_fx_item_effect(uint32_t v)
{
    fx_n(NET_ITEM, 2, v, 5, 0, 0, 0, 0, 0);
}

/* 0x411e34..0x411e4b: finished skid quad in ring slot */
void n2_fx_skid(int slot)
{
    uint32_t q = 0x4a1450u + 76u * (uint32_t)slot;
    fx_n(NET_SKID, 2, q, 0, 0, 0, 0, 0, 0);
    fx_n(REPLAY_SKID, 1, q, 0, 0, 0, 0, 0, 0);
}

/* 0x411448: new particle to the replay recorder */
void n2_fx_particle(uint32_t p)
{
    fx_n(REPLAY_PART, 1, p, 0, 0, 0, 0, 0, 0);
}

/* 0x438020..0x4380ca: force feedback (player car, device on) */
void n2_fx_force_feedback(double x, double y, double lc4)
{
    if (n2_i32(0x4d8168) == 1) {
        double ay = fabs(y);
        fx_n(FORCE_FB, 2, fb(x >= n2_f32(0x468d40) ? ay + x : x - ay), 0, 0, 0, 0, 0, 0);
    } else {
        fx_n(FORCE_FB, 2, fb(x), fb(lc4 + y), 0, 0, 0, 0, 0);
    }
}
