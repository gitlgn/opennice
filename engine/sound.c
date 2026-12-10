/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - the race frame's sound logic in C (see sound.h).
 *
 * Floating point as the rest of the port: floats read as double, double
 * arithmetic in the original's order, F() where the original stores a float,
 * raw dwords where it only copies. x87 compares are written out with their
 * unordered case (NaN) as the original's flag tests decide it.
 */
#include <math.h>
#include "sound.h"

#define CARS        0x4ab8d8u
#define CAR_SIZE    0x778u
#define G_CAM_CAR   0x4af498u
#define G_NCARS     0x4ab8d0u
#define G_DT        0x4d404cu
#define G_OPTIONS   0x4d3e3cu
#define G_SOUND_ON  0x46f5dcu
#define G_NETWORK   0x4c5b00u
#define G_REPLAY    0x4c01dcu     /* replay playback mode (0 = racing) */
#define G_VIEW_ALL  0x4d4664u     /* all cars' wind channel positional */
#define G_FINISHED  0x4ab8b8u     /* cars out of the race (last place = count - this) */
#define G_MODE      0x4ab894u
#define G_START_REF 0x4ab800u

#define CAM_POS     0x485778u
#define CAM_ROT     0x485784u

#define VOL_OWN     0x4c16f8u
#define VOL_OTHER   0x4c3100u
#define VOL_AMB     0x4c3188u
#define CH_ITEM     0x4c16f4u     /* channel of the camera car's +0x578 loop */
#define HEARD       0x4c3108u     /* i16 list of the zones / points heard, -1 ends */

#define DEFS        0x4c2500u
#define DEF_SIZE    0x30u
#define ZONES       0x4c1f00u
#define N_ZONES     0x4c16f0u
#define ZONE_SIZE   0x18u
#define AMB_POINTS      0x4c1700u
#define N_AMB_POINTS    0x4c3104u
#define AMB_POINT_SIZE  0x20u

#define T_FIRST     0x4ab860u     /* time above 0.3 */
#define T_27        0x4ab828u
#define T_55        0x4ab830u

/* sound library (sound.h) */
#define SND_START_VOL 0x452540u
#define SND_START     0x452580u
#define SND_STOP      0x452760u
#define SND_DIST      0x4527b0u
#define SND_VOL       0x452800u
#define SND_PAN       0x452890u
#define SND_FREQ      0x452900u
#define SND_MODE      0x4529a0u
#define SND_LISTENER  0x452a20u
#define SND_POS       0x452b70u
#define SND_UPDATE    0x452c90u
#define SND_ECHO      0x4522f0u
#define NET_SOUNDS    0x44c000u

#define ONE_F       0x3f800000u

static uint32_t fbits(double x)
{
    float f = (float)x;
    uint32_t u;
    memcpy(&u, &f, 4);
    return u;
}

static uint32_t fx0(uint32_t fn)
{
    return n2_fx(fn, 0, NULL);
}
static uint32_t fx1(uint32_t fn, uint32_t a)
{
    return n2_fx(fn, 1, &a);
}
static uint32_t fx2(uint32_t fn, uint32_t a, uint32_t b)
{
    uint32_t v[2];
    v[0] = a; v[1] = b;
    return n2_fx(fn, 2, v);
}
static uint32_t fx3(uint32_t fn, uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t v[3];
    v[0] = a; v[1] = b; v[2] = c;
    return n2_fx(fn, 3, v);
}
static uint32_t fx4(uint32_t fn, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    uint32_t v[4];
    v[0] = a; v[1] = b; v[2] = c; v[3] = d;
    return n2_fx(fn, 4, v);
}
/* channel position from a car: position +0xac.., velocity +0x114.. */
static void fx_car_pos(uint32_t ch, uint32_t car)
{
    uint32_t v[7];
    v[0] = ch;
    v[1] = n2_u32(car + 0xac); v[2] = n2_u32(car + 0xb0); v[3] = n2_u32(car + 0xb4);
    v[4] = n2_u32(car + 0x114); v[5] = n2_u32(car + 0x118); v[6] = n2_u32(car + 0x11c);
    n2_fx(SND_POS, 7, v);
}

/* the CRT sqrt 0x45c584: a negative operand gives the x87 indefinite NaN */
static double sqrt87(double x)
{
    return x < 0 ? -NAN : sqrt(x);
}

/* fcomp + test ah, 0x40: equal or unordered */
static int eq_or_nan(double a, double b)
{
    return a == b || a != a || b != b;
}

/* x87 division (no trap on a zero divisor) */
static double div87(double a, double b)
{
    if (b == 0.0) {
        if (a != a)
            return a;
        if (a == 0.0)
            return -NAN;
        return copysign(INFINITY, a) * copysign(1.0, b);
    }
    return a / b;
}

/* ------------------------------------------------------------------ */
/* 0x4201a4..0x42041f                                                 */

N2_API void __cdecl n2_car_sounds(n2_cam_loc *L)
{
    uint32_t car = CARS + CAR_SIZE * n2_u32(G_CAM_CAR);
    uint32_t body = car + 0xa8;
    int opt = (n2_u32(G_OPTIONS) & 0x400000u) != 0;
    double dt = n2_f32(G_DT), s;
    int k;

    L->s[0x38 / 4] = car;
    /* the start sound, once per race (local 0xac), when the car passes 0x4ab800 */
    if (L->s[0xac / 4] == 0 && opt && n2_f32(car + 0x28) > n2_f32(G_START_REF)) {
        if ((int32_t)fx4(SND_START_VOL, 0x1e, 0, 3, ONE_F) >= 0)
            L->s[0xac / 4] = 1;
    }
    if (n2_u32(G_MODE) == 0 && opt) {
        /* k = 0: leading (rank 1), sounds 0x1c / 0x1d after 10 / 30 s, timer +0x4e4;
         * k = 1: last of more than two cars still racing, 0x1a / 0x1b, timer +0x4e8 */
        for (k = 0; k < 2; k++) {
            uint32_t t = car + (k ? 0x4e8u : 0x4e4u);
            int rank = k ? n2_i32(G_NCARS) - n2_i32(G_FINISHED) : 1;
            uint32_t s10 = k ? 0x1au : 0x1cu, s30 = k ? 0x1bu : 0x1du;
            if ((k == 0 || rank > 2) && n2_i32(car + 0x14) == rank && !(n2_u32(body) & 0x61000u)) {
                uint32_t old_raw = n2_u32(t);
                double old = n2_f32(t), now = F(dt + old);
                L->s[0x14 / 4] = old_raw;
                n2_put_f32(t, now);
                L->s[0x18 / 4] = n2_u32(t);
                if (!(old >= 10.0) && now >= 10.0)
                    fx4(SND_START_VOL, s10, 0, 3, ONE_F);
                if (!(old >= 30.0) && n2_f32(t) >= 30.0)
                    fx4(SND_START_VOL, s30, 0, 3, ONE_F);
            } else
                n2_put_u32(t, 0);
        }
    }
    s = n2_f32(body + 0x190);
    if (s > 0.3) {
        n2_put_f32(T_FIRST, dt + n2_f32(T_FIRST));
        if (s >= 27.77777777778 && eq_or_nan(n2_f32(T_27), 0.0))
            n2_put_u32(T_27, n2_u32(T_FIRST));
        if (s >= 55.55555555556 && eq_or_nan(n2_f32(T_55), 0.0))
            n2_put_u32(T_55, n2_u32(T_FIRST));
    } else
        n2_put_u32(T_FIRST, 0);
}

/* ------------------------------------------------------------------ */
/* 0x442130                                                           */

/* engine pitch share of a car: (+0x224 / +0x23c - 0.75) x 8 clamped to 0..1, x +0x278 */
static double engine_mix(uint32_t car)
{
    double t = F(div87(n2_f32(car + 0x224), n2_f32(car + 0x23c)) - 0.75);
    t = F(t * 8.0);
    if (!(t >= 0.0))
        t = 0.0;
    if (t > 1.0)
        t = 1.0;
    return F(n2_f32(car + 0x278) * t);
}

/* one engine channel (+0x724 low, +0x72c high): position, mode, volume, pitch */
static void engine_channel(uint32_t car, int idx, uint32_t ch, double mix, int high)
{
    double v;
    fx_car_pos(ch, car);
    v = F(0.5 - n2_f32(car + 0x278) * -0.4);
    if ((uint32_t)idx == n2_u32(G_CAM_CAR) && n2_u32(G_REPLAY) == 0) {
        v = F(v * n2_f32(VOL_OWN) * 0.5);
        fx2(SND_MODE, ch, 1);
    } else {
        fx2(SND_MODE, ch, 2);
        v = F(v * n2_f32(VOL_OTHER));
    }
    fx2(SND_VOL, ch, fbits(sqrt87(high ? mix : 1.0 - mix) * v));
    fx2(SND_FREQ, ch, fbits(div87(n2_f32(car + 0x224), n2_f32(car + 0x26c))));
}

static int in_range(int32_t rp, int32_t first, int32_t last)
{
    if (last >= first)
        return first <= rp && rp <= last;
    return rp >= first || rp <= last;
}

/* min + rand() % (max - min) (no draw when max <= min), in tenths of a second */
static double rand_delay(int32_t mn, int32_t mx)
{
    int32_t v = mn, r = mx - mn;
    if (r > 0)
        v = mn + n2_rand() % r;
    return F(F((double)v) * 0.1);
}

N2_API void __cdecl n2_ambient_frame(uint32_t road_point)
{
    int32_t rp = (int32_t)road_point;
    uint32_t cam, heard = 0;
    double dt;
    int i;

    n2_put_i16(HEARD, -1);
    if (n2_u32(G_SOUND_ON) == 0)
        return;
    cam = CARS + CAR_SIZE * n2_u32(G_CAM_CAR);
    {
        uint32_t v[7];
        v[0] = n2_u32(CAM_POS); v[1] = n2_u32(CAM_POS + 4); v[2] = n2_u32(CAM_POS + 8);
        v[3] = CAM_ROT;
        v[4] = n2_u32(cam + 0x114); v[5] = n2_u32(cam + 0x118); v[6] = n2_u32(cam + 0x11c);
        n2_fx(SND_LISTENER, 7, v);
    }
    if (n2_u32(G_NETWORK))
        fx0(NET_SOUNDS);
    /* the camera car's +0x578 loop (sound 0x16) */
    if (n2_i16(cam + 0x578) == 0) {
        if (n2_i32(CH_ITEM) >= 0) {
            fx1(SND_STOP, n2_u32(CH_ITEM));
            n2_put_u32(CH_ITEM, 0xffffffffu);
        }
    } else if (n2_i32(CH_ITEM) < 0)
        n2_put_u32(CH_ITEM, fx4(SND_START_VOL, 0x16, 1, 0, ONE_F));

    /* every car: engine (+0x724 / +0x72c), skid (+0x734), wind (+0x738), +0x73c */
    for (i = 0; i < n2_i32(G_NCARS); i++) {
        uint32_t car = CARS + CAR_SIZE * (uint32_t)i;
        int own = (uint32_t)i == n2_u32(G_CAM_CAR);
        double mix;
        if (n2_i32(car + 0x73c) >= 0)
            fx_car_pos(n2_u32(car + 0x73c), car);
        mix = n2_i32(car + 0x72c) >= 0 ? engine_mix(car) : 0.0;
        if (n2_i32(car + 0x724) >= 0) {
            engine_channel(car, i, n2_u32(car + 0x724), mix, 0);
            /* skid: +0x248 below 0, +0x224 above 3000, +0x228 equal to +0x278 */
            if (!(n2_f32(car + 0x248) >= 0.0) && n2_f32(car + 0x224) > 3000.0
                && eq_or_nan(n2_f32(car + 0x228), n2_f32(car + 0x278))
                && own && n2_u32(G_REPLAY) == 0 && !(n2_u32(car + 0xa8) & 0x400u)) {
                if (n2_i32(car + 0x734) < 0)
                    n2_put_u32(car + 0x734, fx4(SND_START_VOL, 0xd, 1, 1, ONE_F));
                if (n2_i32(car + 0x734) >= 0) {
                    double t = F(div87(-n2_f32(car + 0x248) * 5.0, n2_f32(car + 0x25c)));
                    if (t > 1.0)
                        t = 1.0;
                    fx2(SND_VOL, n2_u32(car + 0x734), fbits(t * n2_f32(VOL_OWN)));
                }
            } else if (n2_i32(car + 0x734) >= 0) {
                fx1(SND_STOP, n2_u32(car + 0x734));
                n2_put_u32(car + 0x734, 0xffffffffu);
            }
        }
        if (n2_i32(car + 0x72c) >= 0)
            engine_channel(car, i, n2_u32(car + 0x72c), mix, 1);
        /* wind: (+0x1a8 / +0x184 - 0.9) x 0.15 clamped, sqrt, x 0.4 x own volume */
        if (own || n2_u32(G_VIEW_ALL) != 0) {
            double w = F(div87(n2_f32(car + 0x1a8), n2_f32(car + 0x184)) - 0.9);
            w = F(w * 0.15);
            if (!(w >= 0.0))
                w = 0.0;
            if (w > 1.0)
                w = 1.0;
            w = F(sqrt87(w));
            w = F(w * 0.4);
            w = F(w * n2_f32(VOL_OWN));
            if (w > 0.003) {
                if (n2_i32(car + 0x738) < 0)
                    n2_put_u32(car + 0x738, fx3(SND_START, 0, 1, n2_u32(G_VIEW_ALL) ? 2 : 1));
                if (n2_i32(car + 0x738) >= 0) {
                    fx2(SND_VOL, n2_u32(car + 0x738), fbits(w));
                    if (n2_u32(G_VIEW_ALL))
                        fx_car_pos(n2_u32(car + 0x738), car);
                }
                continue;
            }
        }
        if (n2_i32(car + 0x738) >= 0) {
            fx1(SND_STOP, n2_u32(car + 0x738));
            n2_put_u32(car + 0x738, 0xffffffffu);
        }
    }

    /* road-range zones */
    dt = n2_f32(G_DT);
    for (i = 0; i < n2_i32(N_ZONES); i++) {
        uint32_t z = ZONES + ZONE_SIZE * (uint32_t)i;
        int32_t def = n2_i16(z + 4);
        uint32_t d = DEFS + DEF_SIZE * (uint32_t)def;
        int16_t handle = n2_i16(z + 6);
        if (rp >= n2_i16(z) && rp <= n2_i16(z + 2)) {       /* no wrap here */
            if (handle < 0) {
                if (n2_i16(z + 0x14) == 0)
                    fx1(SND_ECHO, 1);
                n2_put_i16(z + 0x14, 1);
                continue;
            }
            n2_put_i16(HEARD + 2 * heard, (int16_t)def);
            heard++;
            if (n2_i16(d + 2) != 0) {
                /* looped: two channels (pitch 0.95 / 1.05, pan 0.7 / -0.7), fading in over 1 s */
                double vol;
                uint32_t vb;
                if (n2_i16(z + 0x14) == 0) {
                    if (n2_i16(z + 0x10) < 0) {
                        int16_t ch = (int16_t)fx3(SND_START, (uint32_t)(int32_t)handle, 1, 1);
                        n2_put_i16(z + 0x10, ch);
                        if (ch >= 0) {
                            fx2(SND_FREQ, (uint32_t)(int32_t)ch, 0x3f733333u);
                            fx2(SND_PAN, (uint32_t)(int32_t)n2_i16(z + 0x10), 0x3f333333u);
                        }
                    }
                    if (n2_i16(z + 0x12) < 0) {
                        int16_t ch = (int16_t)fx3(SND_START, (uint32_t)(int32_t)n2_i16(z + 6), 1, 1);
                        n2_put_i16(z + 0x12, ch);
                        if (ch >= 0) {
                            fx2(SND_FREQ, (uint32_t)(int32_t)ch, 0x3f866666u);
                            fx2(SND_PAN, (uint32_t)(int32_t)n2_i16(z + 0x12), 0xbf333333u);
                        }
                    }
                    n2_put_i16(z + 0x14, 1);
                    n2_put_u32(z + 0xc, 0);
                }
                n2_put_f32(z + 0xc, dt + n2_f32(z + 0xc));
                if (n2_f32(z + 0xc) > 1.0)
                    n2_put_u32(z + 0xc, ONE_F);
                vol = F(n2_f32(d + 8) * n2_f32(z + 0xc) * n2_f32(VOL_AMB) * 0.25);
                vb = fbits(vol);
                if (n2_i16(z + 0x10) >= 0)
                    fx2(SND_VOL, (uint32_t)(int32_t)n2_i16(z + 0x10), vb);
                if (n2_i16(z + 0x12) >= 0)
                    fx2(SND_VOL, (uint32_t)(int32_t)n2_i16(z + 0x12), vb);
            } else {
                /* one-shot at random intervals: first delay +0x10..+0x12, then +0xc..+0xe */
                if (n2_i16(z + 0x14) == 0) {
                    if (n2_i16(d + 0x12) <= 0)
                        n2_put_u32(z + 8, 0);
                    else
                        n2_put_f32(z + 8, rand_delay(n2_i16(d + 0x10), n2_i16(d + 0x12)));
                    n2_put_i16(z + 0x14, 1);
                }
                n2_put_f32(z + 8, n2_f32(z + 8) - dt);
                if (!(n2_f32(z + 8) > 0.0)) {
                    int32_t ch;
                    n2_put_f32(z + 8, rand_delay(n2_i16(d + 0xc), n2_i16(d + 0xe)));
                    ch = (int32_t)fx3(SND_START, (uint32_t)(int32_t)n2_i16(z + 6), 0, 1);
                    if (ch >= 0)
                        fx2(SND_VOL, (uint32_t)ch, n2_u32(d + 8));
                }
            }
        } else if (n2_i16(z + 0x14) != 0) {
            if (handle < 0) {
                n2_put_i16(z + 0x14, 0);
                fx1(SND_ECHO, 0);
            } else if (n2_i16(d + 2) != 0) {
                /* looped: fade out, stop both channels at 0 */
                double t = F(n2_f32(z + 0xc) - dt);
                n2_put_f32(z + 0xc, t);
                if (!(t >= 0.0)) {
                    n2_put_u32(z + 0xc, 0);
                    n2_put_i16(z + 0x14, 0);
                    if (n2_i16(z + 0x10) >= 0) {
                        fx1(SND_STOP, (uint32_t)(int32_t)n2_i16(z + 0x10));
                        n2_put_i16(z + 0x10, -1);
                    }
                    if (n2_i16(z + 0x12) >= 0) {
                        fx1(SND_STOP, (uint32_t)(int32_t)n2_i16(z + 0x12));
                        n2_put_i16(z + 0x12, -1);
                    }
                } else {
                    uint32_t vb = fbits(n2_f32(d + 8) * t * n2_f32(VOL_AMB) * 0.25);
                    if (n2_i16(z + 0x10) >= 0)
                        fx2(SND_VOL, (uint32_t)(int32_t)n2_i16(z + 0x10), vb);
                    if (n2_i16(z + 0x12) >= 0)
                        fx2(SND_VOL, (uint32_t)(int32_t)n2_i16(z + 0x12), vb);
                }
            }
        }
    }

    /* point sounds: positional, heard between their two road points (wrapping) */
    for (i = 0; i < n2_i32(N_AMB_POINTS); i++) {
        uint32_t p = AMB_POINTS + AMB_POINT_SIZE * (uint32_t)i;
        if (in_range(rp, n2_i16(p + 0x1c), n2_i16(p + 0x1e))) {
            uint32_t v[7];
            n2_put_i16(HEARD + 2 * heard, n2_i16(p + 0x18));
            heard++;
            v[1] = n2_u32(p); v[2] = n2_u32(p + 4); v[3] = n2_u32(p + 8);
            v[4] = v[5] = v[6] = 0;
            if (n2_i16(p + 0x1a) < 0) {
                int32_t ch = (int32_t)fx3(SND_START, (uint32_t)(int32_t)n2_i16(p + 0x14), 1, 2);
                if (ch >= 0) {
                    v[0] = (uint32_t)ch;
                    n2_fx(SND_POS, 7, v);
                    fx2(SND_VOL, (uint32_t)ch, fbits(n2_f32(p + 0xc) * n2_f32(VOL_AMB)));
                    fx2(SND_DIST, (uint32_t)ch, n2_u32(p + 0x10));
                }
                n2_put_i16(p + 0x1a, (int16_t)ch);
            } else {
                v[0] = (uint32_t)(int32_t)n2_i16(p + 0x1a);
                n2_fx(SND_POS, 7, v);
                fx2(SND_VOL, (uint32_t)(int32_t)n2_i16(p + 0x1a), fbits(n2_f32(p + 0xc) * n2_f32(VOL_AMB)));
            }
        } else if (n2_i16(p + 0x1a) >= 0) {
            fx1(SND_STOP, (uint32_t)(int32_t)n2_i16(p + 0x1a));
            n2_put_i16(p + 0x1a, -1);
        }
    }
    fx0(SND_UPDATE);
    n2_put_i16(HEARD + 2 * heard, -1);
}
