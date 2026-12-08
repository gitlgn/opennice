/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - items (option 0x40), part 1: the computer drivers' item use
 * 0x42c0f0, the hand-out 0x44a1d0, the frame routine 0x443fa0 with item use
 * 0x443ef0 and the effect object spawner 0x447050 (tools/race.py in C).
 *
 * Floating point as race.py: engine floats read as double, arithmetic double,
 * F() rounds like a store to a float field. Calls into the game's sound,
 * replay and network code go through n2_fx with the original's arguments.
 */
#include <math.h>
#include "items_ai.h"

#define G_TIME       0x4d4048u
#define G_MODE       0x4ab894u
#define G_PLAYER     0x4ab8c0u
#define G_OPTIONS    0x4d3e3cu
#define G_LAP_LEN    0x4af530u
#define G_VIEW       0x4af498u
#define G_NET_HOST   0x4c5b00u
#define G_ITEM_PICK  0x4af4a0u      /* i16 count */
#define G_ITEM_LIST  0x4af4a8u      /* i16 [] candidate slots */
#define G_ITEM_CAR   0x4af52cu
#define G_MSG_TIME   0x4ab880u
#define G_MSG        0x4ab808u
#define G_FX_COUNT   0x4c47f0u
#define G_FX         0x4c47f8u
#define FX_SIZE      0x48u
#define G_PICKUPS    0x4c42a4u
#define G_PICKUP     0x4c42b0u
#define PICKUP_SIZE  0x54u
#define G_DEBUG      0x4d4658u
#define ITEM_COUNTS  0x46e358u
#define DRV_SLOTS    0x4c5bc2u
#define FL           0xa8u
#define ROAD_BASE    0x4b2fb0u
#define ROAD_COUNT   0x4b2e70u

#define SND_START    0x452580u
#define SND_POS      0x452b70u
#define SND_RANGE    0x4527b0u
#define SND_PITCH    0x452800u
#define SND_STOP     0x452760u
#define REPLAY_SOUND 0x43b610u
#define REPLAY_STOP  0x43b6b0u
#define NET_MSG      0x44c910u
#define NET_EVENT    0x44bf30u
#define NET_RELEASE  0x44bfb0u

#define CAR(c)   (CARS + CAR_SIZE * (uint32_t)(c))

static void put_i16(uint32_t at, int v) { n2_put_i16(at, (int16_t)(v & 0xffff)); }
static double xsqrt(double x) { return sqrt(x); }

static int irem(int a, int b)
{
    int r;
    if (b == 0)
        return 0;                       /* the original would fault (idiv) */
    r = (a < 0 ? -a : a) % (b < 0 ? -b : b);
    return a < 0 ? -r : r;
}

static uint32_t fbits(double x)
{
    float f = (float)x;
    uint32_t u;
    memcpy(&u, &f, 4);
    return u;
}

static uint32_t slot_addr(int c, int j) { return DRV_SLOTS + 372u * (uint32_t)c + 8u * (uint32_t)j; }

/* ------------------------------------------------------------ 0x443ef0 */
static void item_use(int c)
{
    int j = n2_i16(CAR(c) + 0x3da);
    uint32_t s;
    if (j < 0)
        return;
    s = slot_addr(c, j);
    if (n2_i16(s) == 1 && j <= 21 && (j == 0 || j == 3))
        put_i16(s, 0);
}

N2_API void __cdecl n2_item_use(int c) { item_use(c); }

/* ------------------------------------------------------------ 0x447050 */
static void effect_spawn(double x, double y, double z, double dx, double dy, double dz,
                         int kind, int car, uint32_t road, uint32_t mat)
{
    uint32_t e = 0;
    int i, found = 0;
    if (n2_i32(G_FX_COUNT) >= 32)
        return;
    for (i = 0; i < 32; i++) {
        e = G_FX + FX_SIZE * (uint32_t)i;
        if (n2_i16(e) < 0) {
            found = 1;
            break;
        }
    }
    if (!found)
        return;
    if (kind == 1) {
        double n;
        dx = F((double)((n2_rand() & 0xff) - 0x80) * 0.00025 + dx);
        dy = F((double)((n2_rand() & 0xff) - 0x80) * 0.00025 + dy);
        dz = F((double)((n2_rand() & 0xff) - 0x80) * 0.00025 + dz);
        n = F(xsqrt(dx * dx + dy * dy + dz * dz));
        dx = F(n2_div(dx, n));
        dy = F(n2_div(dy, n));
        dz = F(n2_div(dz, n));
    }
    n2_put_u32(G_FX_COUNT, (uint32_t)n2_i32(G_FX_COUNT) + 1u);
    put_i16(e, kind);
    put_i16(e + 2, car);
    n2_put_f32(e + 0x14, F(dx * 300.0));
    n2_put_f32(e + 0x18, F(dy * 300.0));
    n2_put_f32(e + 0x1c, F(dz * 300.0));
    n2_put_f32(e + 8, x);
    n2_put_f32(e + 0xc, y);
    n2_put_f32(e + 0x10, z);
    n2_copy(e + 0x24, mat, 36);
    put_i16(e + 4, (int)road);
    n2_put_f32(e + 0x20, F(120.0 / 300.0));
}

N2_API void __cdecl n2_effect_spawn(float x, float y, float z, float dx, float dy, float dz,
                                    int kind, int car, int road, uint32_t mat)
{
    effect_spawn(x, y, z, dx, dy, dz, kind, car, (uint32_t)road, mat);
}

/* ------------------------------------------------------------ 0x44a1d0 */
N2_API void __cdecl n2_give_items(int d)
{
    static const int ready[19] = {8, 0, 6, 5, 13, 20, 1, 9, 2, 7, 3, 4, 11, 10, 16, 19, 18, 17, 15};
    static const int kind[8][2] = {{8, 0}, {0, 1}, {6, 2}, {5, 3}, {13, 4}, {20, 5}, {1, 6}, {9, 7}};
    uint32_t D = DRV_SLOTS + 372u * (uint32_t)d;
    int j, e;
    for (j = 0; j < 22; j++) {
        put_i16(D + 8u * (uint32_t)j, -1);
        put_i16(D + 8u * (uint32_t)j + 6, -1);
    }
    put_i16(D - 0x96 + 0x56, (n2_u32(G_OPTIONS) & 0x4000000u) ? 1 : 0);
    if (n2_u32(G_OPTIONS) & 0x40u) {
        for (j = 0; j < 19; j++)
            put_i16(D + 8u * (uint32_t)ready[j], 0);
        for (j = 0; j < 8; j++)
            put_i16(D + 8u * (uint32_t)kind[j][0] + 6, kind[j][1]);
        for (j = 0; j < 22; j++)
            n2_copy(D + 8u * (uint32_t)j + 2, ITEM_COUNTS + 2u * (uint32_t)j, 2);
    }
    for (e = 0; e < 8; e++) {
        uint32_t p = DRV_SLOTS - 0x96 + 0x62 + 372u * (uint32_t)e;
        uint32_t zero[6] = {0, 0, 0, 0, 0, 0};
        n2_wr(p, zero, 24);
    }
}

/* ------------------------------------------------------------ 0x443fa0 */
#ifdef N2_TEST
static uint32_t g_msg[8];
N2_API const uint32_t *n2t_items_msg(void) { return g_msg; }
#endif

/* slot 4: the machine's box against every other car's (0x4444bc..0x44488f) */
static void item_hits(int c, uint32_t a, uint32_t s)
{
    int n = n2_i32(CAR_COUNT), oi, k;
    for (oi = 0; oi < n; oi++) {
        uint32_t o, bit, fl;
        double dx, dy, dz, g, L30, L20, L1c, L24, h;
        if (oi == c)
            continue;
        o = CAR(oi);
        dx = F(n2_f32(o + 0xac) - n2_f32(a + 0xac));
        dy = F(n2_f32(o + 0xb0) - n2_f32(a + 0xb0));
        dz = F(n2_f32(o + 0xb4) - n2_f32(a + 0xb4));
        if (dx * dx + dy * dy + dz * dz >= 10000.0)
            continue;
        g = n2_f32(o + 0x18c);
        L30 = F(n2_f32(a + 0x6c) + g);
        L20 = F(n2_f32(a + 0x74) + g);
        L1c = F(n2_f32(a + 0x70) - g);
        L24 = F(n2_f32(a + 0x18c) + g);
        h = F(n2_f32(o + 0x13c) + n2_f32(o + 0x154) + g);
        for (k = 0; k < 4; k++) {
            double u, w, px, py, pz, rx, ry, rz, lx, ly, lz, side;
            if (k & 2) {
                u = n2_f32(o + 0x144);
                w = n2_f32(o + 0x14c);
            } else {
                u = n2_f32(o + 0x138);
                w = n2_f32(o + 0x140);
            }
            if (!(k & 1))
                u = -u;
            px = F(h * n2_f32(o + 0xf4) + w * n2_f32(o + 0xf8) + n2_f32(o + 0xf0) * u + n2_f32(o + 0xac));
            py = F(u * n2_f32(o + 0xfc) + h * n2_f32(o + 0x100) + w * n2_f32(o + 0x104) + n2_f32(o + 0xb0));
            pz = F(w * n2_f32(o + 0x110) + u * n2_f32(o + 0x108) + h * n2_f32(o + 0x10c) + n2_f32(o + 0xb4));
            rx = F(px - n2_f32(a + 0xac));
            ry = F(py - n2_f32(a + 0xb0));
            rz = F(pz - n2_f32(a + 0xb4));
            lx = F(rz * n2_f32(a + 0x108) + ry * n2_f32(a + 0xfc) + n2_f32(a + 0xf0) * rx);
            lz = F(rz * n2_f32(a + 0x10c) + ry * n2_f32(a + 0x100) + rx * n2_f32(a + 0xf4));
            ly = F(rx * n2_f32(a + 0xf8) + rz * n2_f32(a + 0x110) + ry * n2_f32(a + 0x104));
            if (!(lz >= 0.0) || lz >= L24 || lx >= L30 || !(lx > -L30) || ly >= L20 || !(ly > L1c))
                continue;
            side = (n2_f32(a + 0xac) - n2_f32(o + 0xac)) * n2_f32(o + 0xf0)
                 + (n2_f32(a + 0xb0) - n2_f32(o + 0xb0)) * n2_f32(o + 0xfc)
                 + (n2_f32(a + 0xb4) - n2_f32(o + 0xb4)) * n2_f32(o + 0x108);
            bit = F(side) >= 0.0 ? 0x10000u : 0x8000u;
            fl = n2_u32(o + FL);
            if ((fl & bit) == bit)
                break;
            n2_put_u32(o + FL, fl | bit);
            if (n2_u32(G_NET_HOST)) {
                uint32_t m[8], args[4];
                memset(m, 0, sizeof m);
                m[1] = 8u | ((uint32_t)(c & 0xffff) << 16);
                m[2] = (uint32_t)(n2_i32(o) & 0xffff);
                m[3] = bit;
#ifdef N2_TEST
                memcpy(g_msg, m, sizeof m);
#endif
                args[0] = (uint32_t)(uintptr_t)m;
                args[1] = 0;
                n2_fx(NET_MSG, 2, args);
                args[0] = 0xc;
                args[1] = 0x3f800000u;
                args[2] = (uint32_t)c;
                args[3] = 0;
                n2_fx(NET_EVENT, 4, args);
            }
            {
                uint32_t args[7];
                int32_t ch;
                args[0] = 0xc; args[1] = 0; args[2] = 2;
                ch = (int32_t)n2_fx(SND_START, 3, args);
                if (ch >= 0) {
                    args[0] = (uint32_t)ch; args[1] = fbits(px); args[2] = fbits(py); args[3] = fbits(pz);
                    args[4] = args[5] = args[6] = 0;
                    n2_fx(SND_POS, 7, args);
                    args[0] = (uint32_t)ch; args[1] = fbits(40.0);
                    n2_fx(SND_RANGE, 2, args);
                    args[0] = (uint32_t)ch; args[1] = fbits(1.0);
                    n2_fx(SND_PITCH, 2, args);
                }
                args[0] = 0xc; args[1] = fbits(px); args[2] = fbits(py); args[3] = fbits(pz);
                args[4] = fbits(40.0); args[5] = fbits(1.0);
                n2_fx(REPLAY_SOUND, 6, args);
            }
            put_i16(s, 0);
            break;
        }
    }
}

N2_API void __cdecl n2_item_frame(void)
{
    /* per active slot: sound channel field, network object field */
    static const struct { int j; uint32_t ch, net, timer; double lim; } T[] = {
        {0, 0x740, 0x75c, 0x4ec, 0.0}, {3, 0x744, 0x760, 0x4ec, 0.0}, {4, 0x748, 0x764, 0x4f0, 5.0},
        {11, 0x74c, 0x768, 0x4f4, 5.0}, {10, 0x750, 0x76c, 0x4f8, 5.0}, {9, 0x754, 0x770, 0x4fc, 7.0}};
    double dt = n2_f32(G_DT);
    int dbg = n2_u8(G_DEBUG) & 1;
    int n = n2_i32(CAR_COUNT), c;
    for (c = 0; c < n; c++) {
        uint32_t a = CAR(c);
        int j, i;
        if ((n2_u32(a + FL) & 0x80000u) || n2_i16(a + 0x3dc) <= 0)
            continue;
        put_i16(a + 0x578, 0);
        if (n2_i16(a + 0x3da) == 0x14 && n2_i32(G_PICKUPS) > 0) {
            for (i = 0; i < 16; i++) {
                uint32_t e = G_PICKUP + PICKUP_SIZE * (uint32_t)i;
                if (n2_i16(e) >= 0 && n2_i16(e + 6) == c) {
                    put_i16(a + 0x578, 1);
                    break;
                }
            }
        }
        for (j = 0; j < 22; j++) {
            uint32_t s = slot_addr(c, j);
            int st = n2_i16(s), ti = -1;
            for (i = 0; i < 6; i++)
                if (T[i].j == j)
                    ti = i;
            if (st < 0) {
                if (dbg && st == -3)
                    put_i16(s, 0);
                continue;
            }
            if (st == 1 && ti >= 0) {
                int32_t ch = n2_i32(a + T[ti].ch);
                uint32_t args[7];
                if (ch >= 0) {
                    args[0] = (uint32_t)ch;
                    args[1] = n2_u32(a + 0xac); args[2] = n2_u32(a + 0xb0); args[3] = n2_u32(a + 0xb4);
                    args[4] = args[5] = args[6] = 0;
                    n2_fx(SND_POS, 7, args);
                }
                if (j == 0 || j == 3) {
                    double t = F(n2_f32(a + 0x4ec) - dt);
                    n2_put_f32(a + 0x4ec, t);
                    if (!(t > 0.0)) {
                        for (;;) {
                            double x, y, z;
                            n2_put_f32(a + 0x4ec, F(n2_f32(a + 0x4ec) - -0.16666666666666666));
                            x = F(n2_f32(a + 0xac) - n2_f32(a + 0xf4) * -8.0);
                            y = F(n2_f32(a + 0xb0) - n2_f32(a + 0x100) * -8.0);
                            z = F(n2_f32(a + 0xb4) - n2_f32(a + 0x10c) * -8.0);
                            effect_spawn(x, y, z, n2_f32(a + 0xf8), n2_f32(a + 0x104), n2_f32(a + 0x110),
                                         j == 0 ? 0 : 1, c, n2_u32(a + 0xec), a + 0xf0);
                            put_i16(s + 2, n2_i16(s + 2) - 1);
                            if (n2_i16(s + 2) <= 0)
                                put_i16(s, 0);
                            if (n2_u32(a + FL) & 0x21000u)
                                put_i16(s, 0);
                            if (n2_f32(a + 0x4ec) > 0.0)
                                break;
                        }
                    }
                } else {
                    double t = F(dt + n2_f32(a + T[ti].timer));
                    n2_put_f32(a + T[ti].timer, t);
                    if (t >= T[ti].lim) {
                        put_i16(s, 0);
                        if (j == 9) {
                            n2_put_u32(a + FL, n2_u32(a + FL) & 0xfffe7fffu);
                            if (c == n2_i32(G_VIEW)) {
                                n2_put_f32(G_MSG_TIME, 4.0);
                                n2_put_u32(G_MSG, 0x46d950);
                            }
                        }
                    } else if (j == 11) {
                        double k = F(dt * -19.62);
                        n2_put_f32(a + 0x114, F(n2_f32(a + 0xf4) * k + n2_f32(a + 0x114)));
                        n2_put_f32(a + 0x118, F(n2_f32(a + 0x100) * k + n2_f32(a + 0x118)));
                        n2_put_f32(a + 0x11c, F(n2_f32(a + 0x10c) * k + n2_f32(a + 0x11c)));
                    } else if (j == 4) {
                        item_hits(c, a, s);
                    }
                }
            }
            if (n2_i16(s + 4) >= 100)
                put_i16(s, -2);
            if (n2_i16(s) == 1)
                continue;
            if (dbg)
                put_i16(s + 2, n2_i16(ITEM_COUNTS + 2u * (uint32_t)j));
            if (n2_i16(s + 2) <= 0)
                put_i16(s, -3);
            if (ti >= 0) {
                int32_t ch = n2_i32(a + T[ti].ch);
                uint32_t args[3], nv;
                if (ch >= 0) {
                    args[0] = (uint32_t)ch;
                    n2_fx(SND_STOP, 1, args);
                    args[0] = 0xffffffffu; args[1] = (uint32_t)ch; args[2] = n2_u32(a);
                    n2_fx(REPLAY_STOP, 3, args);
                    n2_put_u32(a + T[ti].ch, 0xffffffffu);
                }
                nv = n2_u32(a + T[ti].net);
                if (nv) {
                    args[0] = nv;
                    n2_fx(NET_RELEASE, 1, args);
                    n2_put_u32(a + T[ti].net, 0);
                }
            }
        }
    }
}

/* ------------------------------------------------------------ 0x42c0f0 */
static void item_add(int j, int c, int n)       /* 0x42beb0 */
{
    int k, i;
    if (n2_i16(slot_addr(c, j)) != 0)
        return;
    k = n2_i16(G_ITEM_PICK);
    for (i = 0; i < n; i++) {
        put_i16(G_ITEM_LIST + 2u * (uint32_t)k, j);
        k++;
    }
    put_i16(G_ITEM_PICK, k);
}

static int item_ready(int c, int j) { return n2_i16(slot_addr(c, j)) == 0; }

/* 0x42bf00: car b ahead of car a on a's forward axis */
static int item_aim(uint32_t a, int b)
{
    uint32_t o = CAR(b);
    double fx = n2_f32(a + 0xf8), fy = n2_f32(a + 0x104), fz = n2_f32(a + 0x110), s;
    int idx, n, i;
    uint32_t road;
    s = F((n2_f32(o + 0xb0) - n2_f32(a + 0xb0)) * fy + (n2_f32(o + 0xac) - n2_f32(a + 0xac)) * fx
          + (n2_f32(o + 0xb4) - n2_f32(a + 0xb4)) * fz);
    if (s > 0.0 && s < 1000.0) {
        double dx = F(s * fx + n2_f32(a + 0xac) - n2_f32(o + 0xac));
        double dy = F(s * fy + n2_f32(a + 0xb0) - n2_f32(o + 0xb0));
        double dz = F(s * fz + n2_f32(a + 0xb4) - n2_f32(o + 0xb4));
        double d = F(xsqrt(dx * dx + dy * dy + dz * dz));
        if (d / s < 0.2)
            return n2_f32(o + 0x2b4) * 0.8 > d ? 2 : 1;
    }
    idx = n2_i32(a + 0xec);
    n = n2_i32(ROAD_COUNT);
    road = n2_u32(ROAD_BASE);
    for (i = 0; i < 15; i++) {
        double r = n2_f32(road + 0x68u * (uint32_t)idx + 0x44);
        if (r < 24.0 && r > 0.0)
            return -1;
        idx++;
        if (idx >= n)
            idx -= n;
    }
    return 0;
}

/* race distance of car other ahead of car me, wrapped into half a lap */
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

static int pick_slot(void)
{
    return n2_i16(G_ITEM_LIST + 2u * (uint32_t)irem(n2_rand(), n2_i16(G_ITEM_PICK)));
}

static void ai_items_pick(uint32_t a, int me, int n)
{
    int ne = 0, i, j, k, b, tgt;
    int key[8], car[8];
    n2_put_f32(a + 0x4d0, 0.0);
    j = n2_i16(a + 0x4c4);
    if (j == 0 || j == 3)
        item_use(me);
    if (n2_i16(a + 0x4c4) >= 0) {
        put_i16(a + 0x4c4, -1);
        if (n2_i32(G_ITEM_CAR) >= 0) {
            n2_put_f32(a + 0x4cc, 0.5);
            return;
        }
        n2_put_f32(a + 0x4cc, 5.0);
        if (n2_i16(a + 0x3da) == 20)
            return;
        if (irem(n2_rand(), 3) != 1 || !item_ready(me, 20))
            return;
        put_i16(a + 0x3da, 20);
        n2_put_f32(a + 0x4dc, 1.0);
        return;
    }
    if (n2_i16(a + 0x3da) == 20 && !(n2_f32(a + 0x4cc) > 0.0))
        put_i16(a + 0x3da, 9);
    tgt = n2_i32(G_ITEM_CAR);
    for (b = 0; b < n; b++) {
        uint32_t ob = CAR(b);
        int aim, kv;
        if (b == me || (n2_u32(ob + FL) & 0x21000u))
            continue;
        if (n2_f32(a + 0x4cc) > 0.0 && b != n2_i32(a + 0x4a4))
            continue;
        if (tgt >= 0 && tgt != b)
            continue;
        aim = n2_i32(a + 0x4a4);
        if (aim >= 0 && n2_i32(ob + 0x4a4) == aim)
            continue;
        kv = (n2_rand() & 0x1ff) + ((int)n2_i16(ob + 0x4b4 + 2u * (uint32_t)b) << 8);
        if (b == n2_i32(G_PLAYER))
            kv += 0xa00;
        key[ne] = kv;
        car[ne] = b;
        ne++;
    }
    for (i = 1; i < ne; i++) {                  /* 0x413a70: insertion sort, largest first */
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
    for (k = 0; k < ne; k++) {
        uint32_t ob;
        double g, lo, hi;
        int grudge, res;
        b = car[k];
        ob = CAR(b);
        put_i16(G_ITEM_PICK, 0);
        g = gap(ob, a);
        lo = F(n2_f32(a + 0x420) - n2_f32(ob + 0x41c));
        hi = F(n2_f32(a + 0x41c) - n2_f32(ob + 0x420));
        grudge = n2_i16(a + 0x4b4 + 2u * (uint32_t)b);
        if (g > lo && g < hi) {                 /* alongside */
            double p, dv;
            uint32_t fl = n2_u32(ob + FL);
            if (fl & (n2_f32(a + 0x414) < n2_f32(ob + 0x414) ? 0x10000u : 0x8000u))
                continue;
            p = F((n2_f32(a + 0x414) - n2_f32(ob + 0x414)) * (n2_f32(a + 0x424) - n2_f32(ob + 0x424)));
            if (k >= 3 || !(p < 0.0))
                continue;
            dv = F(n2_f32(a + 0x238) - n2_f32(ob + 0x238));
            if (!(fabs(dv) < 8.3) || dv * g < 0.0 || !(n2_f32(a + 0x238) > 15.0))
                continue;
            if (grudge <= 16 && (n2_rand() & 7) != 1)
                continue;
            if (!item_ready(me, 4))
                continue;
            put_i16(a + 0x4c4, 4);
            put_i16(a + 0x3da, 4);
            put_i16(a + 0x4c8, b);
            n2_item_fire(me);
            n2_put_f32(a + 0x4cc, n2_i32(G_ITEM_CAR) >= 0 ? 1.0 : 3.0);
            break;
        }
        if (g > 0.0) {                          /* ahead */
            if (g > 500.0)
                continue;
            res = item_aim(a, b);
            if (res < 0)
                continue;
            if (grudge <= 25 && irem(n2_rand(), b + 1) != 1 && n2_i32(G_ITEM_CAR) < 0) {
                if (n2_i32(a + 0x4a4) != b || res != 2)
                    continue;
            }
            if (grudge < 10 && (n2_rand() & 7) != 2) {
                static const int hand[6] = {13, 15, 16, 17, 18, 19};
                if ((n2_rand() & 1) != 1)
                    continue;
                for (i = 0; i < 6; i++)
                    item_add(hand[i], me, 1);
                if (n2_i16(G_ITEM_PICK) == 0)
                    continue;
                j = pick_slot();
                put_i16(a + 0x4c4, j);
                put_i16(a + 0x3da, j);
                put_i16(a + 0x4c8, b);
                n2_item_fire(me);
                n2_put_f32(a + 0x4cc, 5.0);
                break;
            }
            if (res == 0) {
                if (2.0 * (hi - lo) < g && k < 4 && n2_f32(a + 0x238) > 15.0)
                    item_add(8, me, 6);
            } else {
                if (res == 2) {
                    item_add(0, me, 4);
                    if (n2_i16(G_ITEM_PICK) == 0 || !(n2_u32(ob + FL) & 0x18000u))
                        item_add(3, me, 4);
                    item_add(8, me, 8);
                }
                if (grudge >= 10)
                    item_add(6, me, 3);
                item_add(7, me, 2);
            }
            if (n2_i16(G_ITEM_PICK) == 0)
                continue;
            j = pick_slot();
            put_i16(a + 0x4c4, j);
            put_i16(a + 0x3da, j);
            if (j == 8) {
                if (res == 2)
                    put_i16(a + 0x4c6, grudge < 20 ? 5 : grudge / 20 + 5);
                else
                    put_i16(a + 0x4c6, 3);
            } else {
                put_i16(a + 0x4c6, 1);
            }
            n2_put_u32(a + 0x4d4, 0x3e4ccccdu);
            put_i16(a + 0x4c8, b);
            n2_put_f32(a + 0x4cc, 3.0);
            break;
        }
        /* behind */
        if (g < -300.0 || n2_f32(a + 0x238) < 3.0)
            continue;
        if (grudge <= 25 && (n2_rand() & 0xf) != 3) {
            if (n2_i32(a + 0x4a4) != b || g <= -100.0)
                continue;
        }
        if (!(n2_f32(ob + 0x418) > fabs(n2_f32(a + 0x414) - n2_f32(ob + 0x414))))
            continue;
        item_add(1, me, 1);
        item_add(2, me, 1);
        item_add(5, me, 2);
        if (n2_i16(G_ITEM_PICK) == 0)
            continue;
        j = pick_slot();
        put_i16(a + 0x4c4, j);
        put_i16(a + 0x3da, j);
        put_i16(a + 0x4c6, 1);
        n2_put_f32(a + 0x4d4, 0.5);
        put_i16(a + 0x4c8, -1);
        n2_put_f32(a + 0x4cc, n2_i32(G_ITEM_CAR) >= 0 ? 1.0 : 3.0);
        break;
    }
    if (n2_i16(a + 0x4c4) >= 0)
        return;
    if (n2_i32(a + 0x430) == 0 && n2_i32(G_ITEM_CAR) < 0 && !(n2_f32(a + 0x4cc) > 0.0)
        && ((n2_rand() >> 4) & 0x1f) == 13 && n2_f32(a + 0x238) > 5.5) {
        if (n2_i32(a + 0x14) == n2_i32(CAR_COUNT)) {
            j = 5;
        } else {
            int r = n2_rand() & 0xff;
            j = ((r & 0x10) | 4) >> 2;
        }
        if (item_ready(me, j)) {
            put_i16(a + 0x4c4, j);
            put_i16(a + 0x3da, j);
            put_i16(a + 0x4c6, 1);
            n2_put_f32(a + 0x4d4, 0.0);
            put_i16(a + 0x4c8, -1);
            n2_put_f32(a + 0x4cc, 5.0);
        }
    }
    if (n2_i16(a + 0x4c4) < 0 && n2_i32(G_MODE) != 4)
        n2_put_f32(a + 0x4cc, 1.0);
}

static void ai_items_shoot(uint32_t a, int me)
{
    int j = n2_i16(a + 0x4c4);
    double t;
    if (j < 0)
        return;
    t = F(n2_f32(a + 0x4d0) - n2_f32(G_DT));
    n2_put_f32(a + 0x4d0, t);
    if (j > 8 || j == 4)
        return;
    if (j == 0 || j == 3) {
        if (n2_i16(a + 0x4c6) == 0)
            return;
        put_i16(a + 0x4c6, 0);
        n2_item_fire(me);
        return;
    }
    if (t > 0.0)
        return;
    n2_put_f32(a + 0x4d0, F(t + n2_f32(a + 0x4d4)));
    n2_item_fire(me);
    put_i16(a + 0x4c6, n2_i16(a + 0x4c6) - 1);
    if (n2_i16(a + 0x4c6) <= 0 || n2_i16(slot_addr(me, n2_i16(a + 0x4c4))) < 0)
        n2_put_f32(a + 0x4cc, 0.0);
    else
        n2_put_f32(a + 0x4cc, F(n2_f32(a + 0x4d4) - -1.0));
}

N2_API void __cdecl n2_ai_items(uint32_t a)
{
    int me, n, i;
    double dt, t;
    int go;
    if (!(n2_u32(G_OPTIONS) & 0x40u) || n2_i32(CAR_COUNT) < 2)
        return;
    if (n2_f32(G_TIME) < (n2_i32(G_MODE) == 4 ? 8.0 : 15.0))
        return;
    me = n2_i32(a);
    n = n2_i32(CAR_COUNT);
    dt = n2_f32(G_DT);
    if (n2_i16(a + 0x3da) == 20) {
        if (n2_i16(a + 0x578) != 0) {
            t = F(n2_f32(a + 0x4dc) - dt);
            n2_put_f32(a + 0x4dc, t);
            if (t >= 0.0)
                return;
            n2_put_f32(a + 0x4dc, 1.0);
            n2_item_fire(me);
        } else {
            n2_put_f32(a + 0x4dc, F(0.5 - F((double)irem(n2_rand(), 15)) * -0.1));
        }
    }
    if (n2_i32(a + 0x3f4) > 0) {
        int j = n2_i16(a + 0x4c4);
        if (j == 0 || j == 3)
            item_use(me);
        n2_put_f32(a + 0x4cc, 1.0);
        put_i16(a + 0x4c4, -1);
        return;
    }
    for (i = 0; i < n; i++) {
        int v = n2_i16(a + 0x4b4 + 2u * (uint32_t)i);
        put_i16(a + 0x4b4 + 2u * (uint32_t)i, v < -20 ? -20 : v > 50 ? 50 : v);
    }
    if ((n2_u32(a + FL) & 0x21000u) && n2_i16(a + 0x4c4) < 0)
        return;
    t = F(n2_f32(a + 0x4cc) - dt);
    n2_put_f32(a + 0x4cc, t);
    go = t <= 0.0 || (n2_i16(a + 0x4c4) < 0 && t < 4.5 && n2_i32(G_MODE) == 4 && n2_i32(G_ITEM_CAR) < 0);
    if (go)
        ai_items_pick(a, me, n);
    ai_items_shoot(a, me);
}
