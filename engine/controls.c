/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - the player's controls 0x428340 in C.
 *
 * Input (written by the poll 0x448e30, which stays the game's: n2_fx):
 *   u16 0x4d8164 held key bits, u16 0x4d8166 bits that changed this poll,
 *   f32 0x4d8158 steering axis (left < 0 < right),
 *   f32 0x4d815c pedal axis (< 0 throttle, > 0 brake).
 * Key bits (bit k = binding entry k of the table at 0x4d5000, 0x26 bytes each):
 *   0x001 released: gear up; held: launch control when entry 3 (0x008) is unbound
 *   0x002 released: gear down
 *   0x004 held: handbrake (+0x2c0 = -0.5, else 0.5)
 *   0x008 held: launch control (+0x2b8 = -0.5 while +0x270 is set, else 0.5)
 *   0x010 pressed: item fire 0x442b50; released: item use 0x443ef0 (slots 0 / 3)
 *   0x020 / 0x040 pressed: next / previous item slot that has items
 *   0x080 pressed: driving-aid setting 0x4990c0 cycles 0, 1, 2
 *   0x100 reset onto the road (pressed; held for 0.5 s when entry 8 is bound)
 *   0x200 pressed: horn (sound, network object, replay event)
 *
 * Floating point as the rest of the port: floats read as double, double
 * arithmetic in the original's order, F() where the original stores a float.
 */
#include <math.h>
#include "controls.h"
#include "items_ai.h"

#define G_KEYS        0x4d8164u    /* u16 held, u16 changed at +2 */
#define G_AXIS_STEER  0x4d8158u
#define G_AXIS_PEDAL  0x4d815cu
#define G_ASSIST      0x4d4f60u    /* steering assist mode 0 / 1 / 2 */
#define G_BIND_CLUTCH 0x4d5072u    /* i16 of binding entry 3 (key bit 0x008) */
#define G_BIND_RESET  0x4d5132u    /* i16 of binding entry 8 (key bit 0x100) */
#define G_DT          0x4d404cu    /* physics dt */
#define G_DT2         0x4d4650u    /* frame dt */
#define G_TIME        0x4d4048u    /* race time */
#define G_MODE        0x4ab894u
#define G_OPTIONS     0x4d3e3cu
#define OPT_AUTO_REV  0x10000u
#define G_AID         0x4990c0u
#define ROAD_BASE     0x4b2fb0u
#define ROAD_COUNT    0x4b2e70u
#define ROAD_SIZE     0x68u
#define DRV_SLOTS     0x4c5bc2u    /* i16 item count, driver * 372 + slot * 8 */
#define FL            0xa8u
#define FL_NO_PEDALS  0x40000u

#define FN_POLL       0x448e30u
#define FN_SND        0x452540u
#define FN_NET_OBJ    0x44bf30u
#define FN_REPLAY     0x43b610u
#define FN_ITEM_FIRE  0x442b50u

#define HALF          0x3f000000u  /* 0.5f */
#define MHALF         0xbf000000u  /* -0.5f */
#define ONE           0x3f800000u

#define FA(o)    n2_f32(car + (o))
#define PA(o, v) n2_put_f32(car + (o), (v))
#define PU(o, v) n2_put_u32(car + (o), (v))
#define I16(o)   n2_i16(car + (o))
#define P16(o, v) n2_put_i16(car + (o), (int16_t)(v))

/* CRT acos 0x45c894 as the original uses it (the result is stored as a float):
 * outside [+0, 1] (also -0) it takes the error path and gives a NaN, which the
 * caller turns into -0.005 anyway; 1 gives 0. Inside: fpatan(sqrt((1+x)(1-x)), x). */
static double ctl_acos(double x)
{
#if defined(N2_NATIVE)
    if (!(x >= 0.0 && x <= 1.0) || (x == 0.0 && signbit(x)))
        return NAN;
    return x == 1.0 ? 0.0 : n2_atan2(sqrt((1.0 + x) * (1.0 - x)), x);
#elif defined(N2_TEST)
    if (!(x >= 0.0 && x <= 1.0) || (x == 0.0 && signbit(x)))
        return NAN;
    if (x == 1.0)
        return 0.0;
    return atan2(sqrt((1.0 + x) * (1.0 - x)), x);
#else
    if (!(x >= 0.0 && x <= 1.0) || (x == 0.0 && signbit(x)))
        return NAN;
    return ((double(__cdecl *)(double))0x45c894u)(x);
#endif
}

/* steering, assist mode 0: road curvature ahead plus a pull along the road */
static double steer_road(uint32_t car, double g, double c)
{
    uint32_t base = n2_u32(ROAD_BASE), pn, pc, pp;
    int n = n2_i32(ROAD_COUNT), i = n2_i32(car + 0xec), nx = i + 1, pv = i - 1;
    double a1, a2, a3, b1, b2, b3, len, u1, u2, u3, v1, v2, v3, d, k, h, e, an, side;

    if (!(nx < n))
        nx -= n;
    if (pv < 0)
        pv += n;
    pn = base + ROAD_SIZE * (uint32_t)nx;
    pc = base + ROAD_SIZE * (uint32_t)i;
    pp = base + ROAD_SIZE * (uint32_t)pv;
    a1 = F(n2_f32(pn) - n2_f32(pc));
    b1 = F(n2_f32(pc) - n2_f32(pp));
    b2 = F(n2_f32(pc + 4) - n2_f32(pp + 4));
    b3 = F(n2_f32(pc + 8) - n2_f32(pp + 8));
    a2 = F(n2_f32(pn + 4) - n2_f32(pc + 4));
    a3 = F(n2_f32(pn + 8) - n2_f32(pc + 8));
    len = F(sqrt((b1 * b1 + b2 * b2) + b3 * b3));
    u1 = F(b1 / len);
    u2 = F(b2 / len);
    u3 = F(b3 / len);
    len = F(sqrt((a1 * a1 + a2 * a2) + a3 * a3));
    v1 = F(a1 / len);
    v2 = F(a2 / len);
    v3 = F(a3 / len);
    d = F(fabs((v2 * u2 + v1 * u1) + v3 * u3));       /* cosine of the bend */
    h = F(1.0 - FA(0x238) / 14.0);
    k = F((1.0 - d) * 12.0);
    g = F(g + k);
    if (h > 0.0) {
        h = F(h + h);
        if (h > 1.0)
            h = 1.0;
        g = F(h + g);
    }
    PA(0x174, (g * n2_f32(G_AXIS_STEER)) / (3.0 - c));

    /* angle between the car's forward axis and the road direction */
    e = F((v1 * FA(0xf8) + v3 * FA(0x110)) + v2 * FA(0x104));
    if (!(e >= 0.0)) {
        e = -e;
        v1 = -v1;
        v2 = -v2;
        v3 = -v3;
    }
    an = F(ctl_acos(e));
    side = (FA(0xf0) * v1 + FA(0xfc) * v2) + FA(0x108) * v3;
    if (!(side >= 0.0))
        an = -an;
    an = F(an * 0.1);
    if (!(an >= -0.005))
        an = F(-0.005f);
    if (an > 0.005)
        an = F(0.005f);
    return an + FA(0x174);
}

/* item slot cycling (key bits 0x20 / 0x40): the next slot in direction dir that
 * has items; item use runs with the old slot, then the new one is selected */
static void item_cycle(uint32_t car, int dir)
{
    int j = I16(0x3da), k;
    int32_t d = n2_i32(car);
    if (j < 0)
        j = 0;
    for (k = 0; k < 22; k++) {
        j += dir;
        if (dir > 0 && j >= 22)
            j -= 22;
        if (dir < 0 && j < 0)
            j += 22;
        if (n2_i16(DRV_SLOTS + 372u * (uint32_t)d + 8u * (uint32_t)j) >= 0) {
            n2_item_use(d);
            P16(0x3da, j);
            return;
        }
    }
    P16(0x3da, -1);
}

N2_API void __cdecl n2_player_controls(uint32_t car)
{
    uint32_t keys, pressed, released, held, arg[6];
    double c, x, s, q, g, w, y, p, r, t, lim;
    int mode, gear, auto_rev;

    n2_fx(FN_POLL, 0, NULL);
    keys = n2_u32(G_KEYS);
    held = keys & 0xffffu;
    pressed = held & (keys >> 16);
    released = ~held & (keys >> 16) & 0xffffu;

    /* forward speed: steering is softened when going backwards (c in 0..2) */
    c = F(((FA(0x110) * FA(0x11c) + FA(0x104) * FA(0x118)) + FA(0xf8) * FA(0x114) - -1.0) / -10.0);
    if (!(c >= 0.0))
        c = 0.0;
    if (c > 2.0)
        c = 2.0;

    mode = n2_i32(G_ASSIST);
    if (mode == 0 || mode == 1 || mode == 2) {
        s = (FA(0x114) * FA(0x114) + FA(0x118) * FA(0x118)) + FA(0x11c) * FA(0x11c);
        x = n2_f32(G_AXIS_STEER);
        if (mode == 2) {
            q = F(sqrt(s) / 50.0);
            g = F(1.0 / (q * q - -1.0));
            PA(0x174, (g * x) / (3.0 - c));
        } else if (mode == 1) {
            q = F(sqrt(s) / 30.0);
            g = F(1.0 / (q * q - -1.0));
            w = F(x * x);
            if (!(x >= 0.0))
                w = -w;
            y = F(x * 0.3 - w * -0.6);
            PA(0x174, (y * g) / (3.0 - c));
        } else {
            q = F(sqrt(s) / 20.0);
            g = F(1.0 / (q - -1.0));
            g = F(g * 0.6);
            PA(0x174, steer_road(car, g, c));
        }
    }
    /* less steering at low engine speed: +0x140 - +0x14c, clamped to +-0.8 */
    r = F((FA(0x140) - FA(0x14c)) / 25.775);
    t = F(r * FA(0x174));
    PA(0x174, t);
    if (t > 0.8)
        PU(0x174, 0x3f4ccccdu);
    if (!(FA(0x174) >= -0.8))
        PU(0x174, 0xbf4ccccdu);

    /* horn */
    if ((pressed & 0x200) && n2_i32(car + 0x71c) >= 0) {
        arg[0] = n2_u32(car + 0x71c); arg[1] = 0; arg[2] = 0; arg[3] = ONE;
        n2_fx(FN_SND, 4, arg);
        arg[0] = n2_u32(car + 0x71c); arg[1] = ONE; arg[2] = n2_u32(car); arg[3] = 0;
        n2_fx(FN_NET_OBJ, 4, arg);
        arg[0] = n2_u32(car + 0x71c);
        arg[1] = n2_u32(car + 0xac); arg[2] = n2_u32(car + 0xb0); arg[3] = n2_u32(car + 0xb4);
        arg[4] = 0x42700000u; arg[5] = ONE;
        n2_fx(FN_REPLAY, 6, arg);
    }

    if (n2_u32(car + FL) & FL_NO_PEDALS) {
        p = -n2_f32(G_AXIS_PEDAL);
    } else {
        /* gears */
        if ((released & 1) && (FA(0x2b8) >= 0.0 || n2_i16(G_BIND_CLUTCH) >= 0)) {
            gear = I16(0x220);
            if ((gear < I16(0x222) && !(FA(0x534) >= 0.9)) || gear == 0) {
                P16(0x220, gear + 1);
                PU(0x274, HALF);
                PU(0x244, 0);
            }
        }
        if (released & 2) {
            gear = I16(0x220);
            if (gear > -1 && !(FA(0x534) >= 0.9)) {
                P16(0x220, gear - 1);
                PU(0x274, HALF);
                PU(0x244, 0);
            }
        }
        /* launch control (clutch) +0x2b8, handbrake +0x2c0 */
        if (n2_i16(G_BIND_CLUTCH) < 0) {
            if (held & 1) {
                if (FA(0x2b8) >= 0.0 && I16(0x270) != 0)
                    PA(0x2b8, FA(0x2b8) - n2_f32(G_DT2));
            } else
                PU(0x2b8, HALF);
        } else if ((held & 8) && I16(0x270) != 0)
            PU(0x2b8, MHALF);
        else
            PU(0x2b8, HALF);
        PU(0x2c0, (held & 4) ? MHALF : HALF);

        /* items, from 8 s (mode 4) / 15 s race time on */
        lim = n2_i32(G_MODE) == 4 ? 8.0 : 15.0;
        if (n2_f32(G_TIME) > lim) {
            if (pressed & 0x10) {
                arg[0] = n2_u32(car);
                n2_fx(FN_ITEM_FIRE, 1, arg);
            }
            if (released & 0x10) {
                int j = I16(0x3da);
                if (j == 0 || j == 3)
                    n2_item_use(n2_i32(car));
            }
        }

        /* reset onto the road */
        if (n2_i16(G_BIND_RESET) == 0) {
            if (pressed & 0x100)
                n2_grid_place(car, n2_i32(car + 0x43c));
        } else if (held & 0x100) {
            double hold = F(n2_f32(G_DT) + FA(4));
            PA(4, hold);
            if (hold > 0.5)
                n2_grid_place(car, n2_i32(car + 0x43c));
        } else
            PU(4, 0);

        /* pedal axis; option 0x10000: braking at a stop engages reverse (+0x3d8) */
        p = F(-n2_f32(G_AXIS_PEDAL));
        auto_rev = (n2_u32(G_OPTIONS) & OPT_AUTO_REV) != 0;
        if (auto_rev) {
            if (!(p >= 0.0) && I16(0x3d8) == -1 && I16(0x220) != -1 && !(FA(0x534) >= 0.9)) {
                P16(0x3d8, 1);
                P16(0x220, -1);
            }
            if ((p == 0.0 || p != p) && !(FA(0x238) >= 0.5)) {
                if (I16(0x3d8) == 1)
                    P16(0x220, 1);
                P16(0x3d8, -1);
            } else if (I16(0x3d8) == -1)
                P16(0x3d8, 0);
            if (I16(0x3d8) == 1)
                p = -p;
        }
    }

    /* throttle +0x228 / brake +0x22c */
    if (p > 0.0) {
        p = F(p - 0.1);
        if (!(p >= 0.0))
            p = 0.0;
        p = F(p * 1.2);
        if (p > 1.0)
            p = 1.0;
        PU(0x22c, 0);
        PA(0x228, p * p);
    } else {
        p = F(-p - 0.1);
        if (!(p >= 0.0))
            p = 0.0;
        p = F(p * 1.5);
        if (p > 1.0)
            p = 1.0;
        PU(0x228, 0);
        PA(0x22c, p * p);
    }
    if (n2_u32(car + FL) & FL_NO_PEDALS)
        PU(0x22c, HALF);

    if ((pressed & 0x20) && I16(0x3dc) > 1)
        item_cycle(car, 1);
    if ((pressed & 0x40) && I16(0x3dc) > 1)
        item_cycle(car, -1);

    if (pressed & 0x80) {
        int32_t v = n2_i32(G_AID) + 1;
        n2_put_u32(G_AID, (uint32_t)(v > 2 ? 0 : v));
    }
}
