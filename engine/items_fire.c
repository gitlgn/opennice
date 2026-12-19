/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - item fire 0x442b50 and effect object mover 0x447210
 * (tools/race.py item_fire, tools/items_fxobj.py fxobj_frame in C).
 *
 * Floating point as the Python ports: engine floats read as double, arithmetic
 * double, F() rounds like a store to a float field.
 */
#include <math.h>
#include "items_fire.h"

#define G_PLAYER     0x4ab8c0u
#define G_VIEW       0x4af498u
#define G_NET_HOST   0x4c5b00u
#define G_FX_TARGET  0x4c3190u
#define G_FX_COUNT   0x4c47f0u
#define G_FX         0x4c47f8u
#define FX_SIZE      0x48u
#define G_PICKUP     0x4c42b0u
#define PICKUP_SIZE  0x54u
#define DRV_SLOTS    0x4c5bc2u
#define G_MSG_TIME   0x4ab880u
#define G_MSG        0x4ab808u
#define OBJ_TYPES    0x4af550u
#define FL           0xa8u
#define DAMAGE       0x4b4u
#define HUD_HIT_TEXT 0x46d7a0u
#define SIDE_BIT     0x8000u

#define SND_PLAY     0x452540u   /* (id, loop, mode, vol) -> voice or < 0 */
#define SND_RANGE    0x4527b0u   /* (voice, range) */
#define SND_POS      0x452b70u   /* (voice, x, y, z, 0, 0, 0) */
#define SND_PAN      0x452890u   /* (voice, pan) */
#define REPLAY_SOUND 0x43b610u   /* (id, x, y, z, range, vol) */
#define REPLAY_STOP  0x43b6b0u   /* (id, voice, car) */
#define NET_MSG      0x44c910u   /* (message*, flag) */
#define NET_OBJ      0x44bf30u   /* (id, 1.0, car, flag) -> handle (0 offline) */
#define NET_MSG_LOG  0xfffff003u /* test build only: message words */

#define ONE_BITS     0x3f800000u
#define CAR(c)       (CARS + CAR_SIZE * (uint32_t)(c))

static uint32_t fbits(double x)
{
    float f = (float)x;
    uint32_t u;
    memcpy(&u, &f, 4);
    return u;
}

static void put_i16(uint32_t at, int v) { n2_put_i16(at, (int16_t)(v & 0xffff)); }

static uint32_t fx(uint32_t fn, int n, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3,
                   uint32_t a4, uint32_t a5, uint32_t a6)
{
    uint32_t a[7];
    a[0] = a0; a[1] = a1; a[2] = a2; a[3] = a3; a[4] = a4; a[5] = a5; a[6] = a6;
    return n2_fx(fn, n, a);
}

/* sound call 0x452540 (id, loop, mode, volume 1.0): voice or < 0 */
static int32_t snd_play(uint32_t id, uint32_t loop, uint32_t mode)
{
    return (int32_t)fx(SND_PLAY, 4, id, loop, mode, ONE_BITS, 0, 0, 0);
}

/* network message through 0x44c910: kind (i16 at +4), car (+6), other (+8), dword at +0xc
 * (w3) and dword at +0x10 (w4); the original leaves the bytes it does not write as they
 * are on its stack, here they are 0 */
static void net_msg(int kind, int car, int other, uint32_t w3, uint32_t w4, int flag)
{
    uint32_t w[5];
    memset(w, 0, sizeof w);
    w[1] = (uint32_t)(kind & 0xffff) | ((uint32_t)(car & 0xffff) << 16);
    w[2] = (uint32_t)(other & 0xffff);
    w[3] = w3;
    w[4] = w4;
#ifdef N2_TEST
    fx(NET_MSG_LOG, 4, w[1], w[2], w[3], w[4], 0, 0, 0);
    fx(NET_MSG, 2, 0, (uint32_t)flag, 0, 0, 0, 0, 0);
#else
    fx(NET_MSG, 2, (uint32_t)(uintptr_t)w, (uint32_t)flag, 0, 0, 0, 0, 0);
#endif
}

/* ------------------------------------------------------------ item fire */

/* looping item sound: camera car plain, others range 60; voice to car +ch_off */
static int32_t snd_loop(int c, uint32_t a, uint32_t sid, uint32_t ch_off)
{
    int32_t ch;
    if (c == n2_i32(G_VIEW)) {
        ch = snd_play(sid, 1, 0);
    } else {
        ch = snd_play(sid, 1, 2);
        if (ch >= 0)
            fx(SND_RANGE, 2, (uint32_t)ch, fbits(60.0), 0, 0, 0, 0, 0);
    }
    n2_put_u32(a + ch_off, (uint32_t)ch);
    return ch;
}

/* network object for the item at car +off: 0x44bf30 is called offline too (it returns 0 there) */
static void net_obj(uint32_t a, uint32_t sid, uint32_t flag, uint32_t off)
{
    n2_put_u32(a + off, fx(NET_OBJ, 4, sid, ONE_BITS, n2_u32(a), flag, 0, 0, 0));
}

/* 0x442f37: the item cannot be used: a buzz for the camera car */
static void fail_sound(int c)
{
    if (c == n2_i32(G_VIEW))
        snd_play(0x14, 0, 0);
}

/* one-shot item sound at x, y, z (bit patterns), network object, replay event */
static void snd_once(int c, uint32_t a, uint32_t sid, uint32_t x, uint32_t y, uint32_t z, double rng)
{
    if (c == n2_i32(G_VIEW)) {
        snd_play(sid, 0, 0);
    } else {
        int32_t ch = snd_play(sid, 0, 2);
        if (ch >= 0) {
            fx(SND_RANGE, 2, (uint32_t)ch, fbits(rng), 0, 0, 0, 0, 0);
            fx(SND_POS, 7, (uint32_t)ch, x, y, z, 0, 0, 0);
        }
    }
    fx(NET_OBJ, 4, sid, ONE_BITS, n2_u32(a), 0, 0, 0, 0);
    fx(REPLAY_SOUND, 6, sid, x, y, z, fbits(40.0), ONE_BITS, 0);
}

/* shared by the target items: two effect objects on the target, grudges me -> target +10,
 * target -> me -7; network message (kind, value, flag) afterwards */
static void item_hit_target(uint32_t a, int c, int t, int kind, uint32_t value, int flag)
{
    uint32_t ta = CAR(t);
    n2_spawn_fx(ta);
    n2_spawn_fx(ta);
    put_i16(a + DAMAGE + 2u * (uint32_t)t, n2_i16(a + DAMAGE + 2u * (uint32_t)t) + 10);
    put_i16(ta + DAMAGE + 2u * (uint32_t)c, n2_i16(ta + DAMAGE + 2u * (uint32_t)c) - 7);
    if (n2_u32(G_NET_HOST))
        net_msg(kind, c, t, 0, value, flag);
}

N2_API void __cdecl n2_item_fire(int c)
{
    uint32_t a = CAR(c), s;
    int t, j, in_use = 0, count = 0;
    t = (c == n2_i32(G_PLAYER)) ? n2_i32(G_FX_TARGET) : n2_i16(a + 0x4c8);
    j = n2_i16(a + 0x3da);
    if (j < 0)
        return;
    s = DRV_SLOTS + 372u * (uint32_t)c + 8u * (uint32_t)j;
    if (n2_i16(s) != 0 || n2_i16(s + 2) <= 0)
        return;
    switch (j) {
    case 0: case 3: case 4: case 9: case 10: case 11: {
        /* slot: sound, voice field, network field, timer field, count down */
        static const struct { uint32_t sid, ch, net, timer; int down; } T[12] = {
            {7, 0x740, 0x75c, 0x4ec, 0}, {0, 0, 0, 0, 0}, {0, 0, 0, 0, 0}, {7, 0x744, 0x760, 0x4ec, 0},
            {0xb, 0x748, 0x764, 0x4f0, 1}, {0, 0, 0, 0, 0}, {0, 0, 0, 0, 0}, {0, 0, 0, 0, 0},
            {0, 0, 0, 0, 0}, {0x13, 0x754, 0x770, 0x4fc, 1}, {0x12, 0x750, 0x76c, 0x4f8, 1},
            {0x11, 0x74c, 0x768, 0x4f4, 1} };
        int32_t ch;
        if (j == 9) {
            double v = n2_f32(a + 0x518);
            if (!((n2_u32(a + FL) & 0x18000u) && !(v >= 1.0))) {
                fail_sound(c);
                return;
            }
        }
        ch = snd_loop(c, a, T[j].sid, T[j].ch);
        net_obj(a, T[j].sid, 1, T[j].net);
        if (j == 4)
            n2_put_u32(a + T[j].timer, 0);
        if (ch >= 0)
            fx(REPLAY_STOP, 3, T[j].sid, (uint32_t)ch, n2_u32(a), 0, 0, 0, 0);
        n2_put_u32(a + T[j].timer, 0);
        in_use = 1;
        count = T[j].down;
        break;
    }
    case 13: case 16: case 17: case 18: case 19: {
        uint32_t off;
        double secs;
        int kind;
        double tv;
        switch (j) {
        case 13: off = 0x98;  secs = 15.0; kind = 2; break;
        case 16: off = 0x500; secs = 7.0;  kind = 4; break;
        case 17: off = 0x50c; secs = 10.0; kind = 5; break;
        case 18: off = 0x508; secs = 15.0; kind = 6; break;
        default: off = 0x504; secs = 5.0;  kind = 7; break;
        }
        if (t < 0) {
            fail_sound(c);
            return;
        }
        tv = n2_f32(CAR(t) + off);
        if (!(tv == 0.0 || tv != tv || n2_u32(G_NET_HOST))) {
            fail_sound(c);
            return;
        }
        n2_put_f32(CAR(t) + off, secs);
        item_hit_target(a, c, t, kind, fbits(secs), j == 13);
        count = 1;
        break;
    }
    case 15: {                                          /* kick: the target is thrown */
        uint32_t ta;
        double vx, vy, vz;
        if (t < 0) {
            fail_sound(c);
            return;
        }
        ta = CAR(t);
        vy = F(n2_f32(ta + 0x104) * -10.0 - n2_f32(a + 0x118) * 0.3);
        vz = F(n2_f32(ta + 0x110) * -10.0 - n2_f32(a + 0x11c) * 0.3);
        vx = F(n2_f32(ta + 0xf8) * -10.0 - n2_f32(a + 0x114) * 0.3);
        n2_put_f32(ta + 0x118, vy);
        n2_put_f32(ta + 0x11c, vz);
        n2_put_f32(ta + 0x114, vx);
        item_hit_target(a, c, t, 3, 0, 0);
        count = 1;
        break;
    }
    case 20: {                                          /* recall the own dropped object */
        int i;
        uint32_t o = 0;
        if (n2_i16(a + 0x578) == 0) {
            fail_sound(c);
            return;
        }
        for (i = 0; i < 16; i++) {
            o = G_PICKUP + PICKUP_SIZE * (uint32_t)i;
            if (n2_i16(o) >= 0 && n2_i16(o + 6) == c)
                break;
        }
        count = 1;
        if (i < 16) {
            int prev = n2_i16(o + 2);
            double dx, dy, dz, d;
            put_i16(o + 2, c);
            put_i16(o + 6, prev);
            dx = F(n2_f32(o + 0x10) - n2_f32(a + 0xac));
            dy = F(n2_f32(o + 0x14) - n2_f32(a + 0xb0));
            dz = F(n2_f32(o + 0x18) - n2_f32(a + 0xb4));
            d = F(sqrt(dx * dx + dy * dy + dz * dz) / 16.0);
            n2_put_f32(o + 0x1c, F(n2_div(dx, d) + n2_f32(o + 0x1c)));
            n2_put_f32(o + 0x20, F(n2_div(dy, d) + n2_f32(o + 0x20)));
            n2_put_f32(o + 0x24, F(n2_div(dz, d) + n2_f32(o + 0x24)));
            if (n2_u32(G_NET_HOST))
                net_msg(0xb, c, prev, n2_u32(o + 0xc), 0, 1);
        }
        break;
    }
    case 6: case 7: {
        double x = F(n2_f32(a + 0xac) - n2_f32(a + 0xf4) * -6.0);
        double y = F(n2_f32(a + 0xb0) - n2_f32(a + 0x100) * -6.0);
        double z = F(n2_f32(a + 0xb4) - n2_f32(a + 0x10c) * -6.0);
        if (!n2_pickup_spawn((float)x, (float)y, (float)z, (float)n2_f32(a + 0x114),
                             (float)n2_f32(a + 0x118), (float)n2_f32(a + 0x11c), j == 7 ? 1 : 0, c,
                             (int)n2_u32(a + 0xec), a + 0xf0, t))
            return;
        count = 1;
        snd_once(c, a, 0xa, fbits(x), fbits(y), fbits(z), 60.0);
        break;
    }
    case 8: {
        double x = F(n2_f32(a + 0xac) - n2_f32(a + 0xf4) * -6.0);
        double y = F(n2_f32(a + 0xb0) - n2_f32(a + 0x100) * -6.0);
        double z = F(n2_f32(a + 0xb4) - n2_f32(a + 0x10c) * -6.0);
        if (!n2_pool8_spawn(a))
            return;
        count = 1;
        snd_once(c, a, 0xf, fbits(x), fbits(y), fbits(z), 40.0);
        break;
    }
    case 5:
        if (!n2_pool5_spawn(a))
            return;
        count = 1;
        snd_once(c, a, 5, n2_u32(a + 0xac), n2_u32(a + 0xb0), n2_u32(a + 0xb4), 40.0);
        break;
    case 1: case 2:
        if (!n2_proj_fire(c, &in_use, &count))
            return;
        break;
    default:
        break;
    }
    if (in_use)
        put_i16(s, 1);
    if (count)
        put_i16(s + 2, n2_i16(s + 2) - 1);
}

/* ------------------------------------------------------------ effect objects */

#ifdef N2_TEST
#define HIT_ADDR(buf) 0x7eff8000u           /* scratch inside the test's stack region */
#define HIT_RD(buf, k) n2_f32(0x7eff8000u + 4u * (uint32_t)(k))
#else
#define HIT_ADDR(buf) ((uint32_t)(uintptr_t)(buf))
#define HIT_RD(buf, k) ((double)(buf)[k])
#endif

static double dist3(const double p[3], const double o[3])
{
    double dx = F(p[0] - o[0]), dy = F(p[1] - o[1]), dz = F(p[2] - o[2]);
    return F(sqrt(((dx * dx) + (dy * dy)) + (dz * dz)));
}

static void bump(int c, int other, int add)
{
    uint32_t o = CAR(c) + DAMAGE + 2u * (uint32_t)other;
    put_i16(o, n2_i16(o) + add);
}

/* what an object does to the car it hit: side >= 0 a side mesh of a kind 1 shot, else the body */
static void car_hit(uint32_t e, int kind, int owner, int c, int side, int net)
{
    uint32_t a = CAR(c);
    if (side >= 0) {
        uint32_t bit = SIDE_BIT << (side & 1), fl = n2_u32(a + FL);
        if (fl & bit)
            return;
        n2_put_u32(a + FL, fl | bit);
        if (n2_u32(a) == n2_u32(G_VIEW)) {
            int32_t ch = snd_play(6, 0, 1);
            if (ch >= 0)
                fx(SND_PAN, 2, (uint32_t)ch, fbits((side & 1) ? 0.8 : -0.8), 0, 0, 0, 0, 0);
            n2_put_f32(G_MSG_TIME, 4.0);           /* HUD message 0x422f20 */
            n2_put_u32(G_MSG, HUD_HIT_TEXT);
        } else {
            snd_play(6, 0, 1);
        }
        if (net) {
            net_msg(8, owner, c, bit, 0, 0);
            fx(NET_OBJ, 4, 6, ONE_BITS, (uint32_t)c, 0, 0, 0, 0);
        }
        fx(REPLAY_SOUND, 6, 6, n2_u32(a + 0xac), n2_u32(a + 0xb0), n2_u32(a + 0xb4), fbits(30.0), ONE_BITS, 0);
        bump(c, owner, 10);
        bump(owner, c, -15);
        return;
    }
    {
        int k;
        for (k = 0; k < 3; k++) {
            uint32_t o = a + 0x114 + 4u * (uint32_t)k;
            double v = n2_f32(o);
            n2_put_f32(o, F(v - v * 0.15));
        }
    }
    if (kind == 0) {
        double t;
        n2_put_f32(a + 0x524, F(n2_f32(a + 0x524) - -0.01));
        t = F(n2_f32(a + 0x124) - -1.5);
        n2_put_f32(a + 0x124, t > 3.0 ? 3.0 : t);
    }
    if (owner == n2_i32(G_VIEW))
        snd_play(8, 0, 0);
    if (c == n2_i32(G_VIEW))
        snd_play(9, 0, 0);
    if (net) {
        net_msg(0, owner, c, (uint32_t)kind, 0, 0);
        fx(NET_OBJ, 4, 9, ONE_BITS, (uint32_t)c, 0, 0, 0, 0);
    }
    fx(REPLAY_SOUND, 6, 8, n2_u32(a + 0xac), n2_u32(a + 0xb0), n2_u32(a + 0xb4), fbits(30.0), ONE_BITS, 0);
    bump(c, owner, 4);
    bump(owner, c, -1);
    (void)e;
}

N2_API void __cdecl n2_fxobj_frame(void)
{
    int net = n2_u32(G_NET_HOST) != 0;
    uint32_t left = n2_u32(G_FX_COUNT);
    double dt;
    int i;
    if (left == 0)
        return;
    dt = n2_f32(G_DT);
    for (i = 0; i < 32; i++) {
        uint32_t e = G_FX + FX_SIZE * (uint32_t)i;
        int kind, owner, road, rhit, hcar = -1, side = -1, c, k, n;
        double old[3], nw[3], hit[3] = {0.0, 0.0, 0.0}, best, dd[3], half, mid[3];
        if (n2_i16(e) < 0)
            continue;
        kind = n2_i16(e);
        owner = n2_i16(e + 2);
        old[0] = n2_f32(e + 8); old[1] = n2_f32(e + 0xc); old[2] = n2_f32(e + 0x10);
        nw[0] = F(old[0] - (n2_f32(e + 0x14) * dt) * -10.0);
        nw[1] = F(old[1] - (dt * n2_f32(e + 0x18)) * -10.0);
        nw[2] = F(old[2] - (n2_f32(e + 0x1c) * dt) * -10.0);
        n2_put_f32(e + 8, nw[0]);
        n2_put_f32(e + 0xc, nw[1]);
        n2_put_f32(e + 0x10, nw[2]);
        road = n2_road_segment((float)old[0], (float)old[1], (float)old[2], n2_i16(e + 4));
        put_i16(e + 4, road);
        road = n2_i16(e + 4);
        rhit = n2_terrain_ray(old, nw, hit, road, 0);
        best = rhit >= 0 ? dist3(hit, old) : 100000.0;
        dd[0] = F(nw[0] - old[0]); dd[1] = F(nw[1] - old[1]); dd[2] = F(nw[2] - old[2]);
        half = F(sqrt(((dd[0] * dd[0]) + (dd[1] * dd[1])) + (dd[2] * dd[2])) * 0.5);
        mid[0] = F(old[0] - dd[0] * -0.5); mid[1] = F(old[1] - dd[1] * -0.5); mid[2] = F(old[2] - dd[2] * -0.5);
        n = n2_i32(CAR_COUNT);
        for (c = 0; c < n; c++) {
            uint32_t a;
            double u, cen[3], rad, d;
            int typ, styp;
            float outf[3] = {0.0f, 0.0f, 0.0f};
            if (c == owner)
                continue;
            a = CAR(c);
            u = n2_f32(a + 0x18c);
            cen[0] = F(u * n2_f32(a + 0xf4) + n2_f32(a + 0xac));
            cen[1] = F(u * n2_f32(a + 0x100) + n2_f32(a + 0xb0));
            cen[2] = F(u * n2_f32(a + 0x10c) + n2_f32(a + 0xb4));
            typ = n2_i16(a + 0x60);
            rad = F(n2_f32(OBJ_TYPES + 28u * (uint32_t)typ) + half);
            if (dist3(cen, mid) >= rad)
                continue;
            if (n2_mesh_ray_v(old, nw, HIT_ADDR(outf), typ, cen, a + 0xf0, n2_f32(a + 0x90)) >= 0) {
                double out[3];
                out[0] = HIT_RD(outf, 0); out[1] = HIT_RD(outf, 1); out[2] = HIT_RD(outf, 2);
                d = dist3(out, old);
                if (!(d >= best)) {
                    best = d; hcar = c; side = -1; rhit = -1;
                    hit[0] = out[0]; hit[1] = out[1]; hit[2] = out[2];
                }
            }
            if (kind != 1)
                continue;
            styp = n2_i16(a + 0x66);
            for (k = 0; k < 4; k++) {
                double sx, sz, sy, pos[3], out[3];
                if (!(k & 2)) {
                    sx = n2_f32(a + 0x138); sz = n2_f32(a + 0x140);
                } else {
                    sx = n2_f32(a + 0x144); sz = n2_f32(a + 0x14c);
                }
                sy = F((n2_f32(a + 0x154) + n2_f32(a + 0x13c)) + n2_f32(a + 0x18c));
                if (!(k & 1))
                    sx = F(-sx);
                pos[2] = (((sz * n2_f32(a + 0x110)) + (sy * n2_f32(a + 0x10c))) + (sx * n2_f32(a + 0x108))) + n2_f32(a + 0xb4);
                pos[1] = (((sy * n2_f32(a + 0x100)) + (sz * n2_f32(a + 0x104))) + (sx * n2_f32(a + 0xfc))) + n2_f32(a + 0xb0);
                pos[0] = (((sy * n2_f32(a + 0xf4)) + (sz * n2_f32(a + 0xf8))) + (n2_f32(a + 0xf0) * sx)) + n2_f32(a + 0xac);
                outf[0] = outf[1] = outf[2] = 0.0f;
                if (n2_mesh_ray_v(old, nw, HIT_ADDR(outf), styp, pos, a + 0xf0, n2_f32(a + 0x90)) < 0)
                    continue;
                out[0] = HIT_RD(outf, 0); out[1] = HIT_RD(outf, 1); out[2] = HIT_RD(outf, 2);
                d = dist3(out, old);
                if (!(d >= best) || hcar == c) {
                    best = d; hcar = c; side = k; rhit = -1;
                    hit[0] = out[0]; hit[1] = out[1]; hit[2] = out[2];
                }
            }
        }
        if (rhit >= 0 || hcar >= 0) {
            if (hcar >= 0)
                car_hit(e, kind, owner, hcar, side, net);
            n2_put_u32(e + 0x20, 0);
            n2_spawn_particle(hit[0], hit[1], hit[2], 0.0, 0.0, 0.0, 2.0, 1.0, 0xff00);
        }
        {
            double t = F(n2_f32(e + 0x20) - dt);
            n2_put_f32(e + 0x20, t);
            if (!(t > 0.0)) {
                put_i16(e, -1);
                n2_put_u32(G_FX_COUNT, n2_u32(G_FX_COUNT) - 1u);
            }
        }
        left -= 1;
        if (left == 0)
            return;
    }
}
