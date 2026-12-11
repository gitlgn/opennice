/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - replay playback in C (see playback.h): frame 0x43f8f0, skids 0x4412c0,
 * clouds 0x4413b0, objects 0x441610, sounds 0x4410c0, the viewer start's parser and
 * reset (inside 0x43cd20) and the lap-ghost hand-over 0x43bf40.
 *
 * The frame stream is the recorder's (recorder.c): u32 tick, u16 size of the previous
 * frame, u16 size of this one, then per car 56 bytes, 8 bytes of counts (six pool
 * counts, a camera flag, 0), the pool records and the camera record. Each frame
 * the playback decodes the frame at the clock's tick (set A) and the next one (set
 * B) into snapshot records laid out like the recorder's:
 *
 *   cars   8 x 0x70   A 0x4b2fc0, B 0x4c10e8: +0 position, +0xc scale (+0x90),
 *                     +0x10 +0x278, +0x14 +0x224, +0x18 +0x17c, +0x1c +0x1a8,
 *                     +0x20 +0x22c, +0x24 wheels +0x154, +0x34 wheels +0x190,
 *                     +0x44 i16 +0x8, +0x48 flags, +0x4c matrix
 *   pools (race replay only)  A set / B set / live
 *          A 16 x 0x54   0x4c01e8 / 0x4c0728 / 0x4c42b0
 *          B 32 x 0x50   0x4bab98 / 0x4ba198 / 0x4c50f8
 *          C 32 x 0x18   0x4b9b88 / 0x4b9e88 / 0x49c788
 *          D  6 x 0x14   0x4c1520 / 0x4c14a8 / 0x49c710
 *          E  8 x 0x38   0x4c0f28 / 0x4c0d68 / 0x49ca90
 *          sparks 256 x 0x34  0x4b6788 / 0x4b3388 / 0x499310 (free: i16 0)
 *          camera 0x34   0x4c1470 / 0x4c1598 / 0x46de30
 *
 * and writes A * (1 - w) + B * w with w the clock's position inside the tick (a
 * float, like 1 - w); matrices through 0x414900 (blend, re-orthonormalize). A pool
 * entry is blended where both sets hold the same kind, else A's entry is copied.
 *
 * Floating point as the rest of the port: floats read as double, double arithmetic
 * in the original's order, F() where the original stores a float, raw dwords where
 * it only copies. x87 compares are written with their unordered case (NaN) as the
 * original's flag tests decide it.
 */
#include <math.h>
#include "playback.h"
#include "items_proj.h"     /* n2_orthonormalize (0x4145e0) */
#include "road.h"           /* n2_road_segment (0x4169d0) */
#include "race.h"           /* n2_road_offset (0x4167f0) */

#define CARS        0x4ab8d8u
#define CAR_SIZE    0x778u
#define G_NCARS     0x4ab8d0u

#define P_FILE      0x4bb670u
#define P_MODE      0x4ba188u     /* 0 race replay, 1 race ghost, 2 lap ghost */
#define P_NONE      0x4c01d8u     /* no replay / ghost loaded */
#define P_CLOCK     0x4b3368u     /* f64 seconds */
#define P_CLOCK_OLD 0x4c16e0u     /* f64: the clock at the last frame */
#define P_END       0x4c01d0u
#define P_FIRST     0x4bbd90u     /* first / last frame tick */
#define P_LAST      0x4bbd9cu
#define P_FRAME     0x4c16e8u     /* current frame */
#define P_TICK      0x4bbd84u
#define P_FRAMES0   0x4b2fb8u     /* first frame */
#define P_NFRAMES   0x4b3344u
#define P_SIZE      0x4b3374u

#define SKID_PTR    0x4ba18cu
#define SKID_N      0x4bbd98u
#define SKID_AT     0x4b3348u
#define SKID_TABLE  0x4a1450u
#define SKID_SHOWN  0x4a3a74u
#define CLOUD_PTR   0x4bbd8cu
#define CLOUD_N     0x4b3350u
#define CLOUD_AT    0x4c15dcu
#define CLOUD_POOL  0x49cc50u
#define CLOUD_SHOWN 0x4a3a7cu
#define OBJ_PTR     0x4c01e0u
#define OBJ_N       0x4bb59cu
#define OBJ_A       0x4c3998u     /* 0x48 bytes per entry, count 0x4c47f4 */
#define OBJ_A_N     0x4c47f4u
#define OBJ_B       0x4c3198u     /* 0x40 bytes per entry, count 0x4c3194 */
#define OBJ_B_N     0x4c3194u
#define SND_PTR     0x4bbdc0u
#define SND_N       0x4b334cu
#define SND_CH      0x4bb5b0u     /* 32 x (i16 voice, i16 sound, i16 car) */
#define SHOT_PTR    0x4b3380u
#define SHOT_N      0x4bbd78u
#define SHOTS       0x4bbdc8u     /* 0x88 per shot */
#define G_ROT_MAX   0x4c5afcu     /* f32: full turn (2 pi) */

#define ROAD_BASE   0x4b2fb0u
#define ROAD_COUNT  0x4b2e70u
#define ROAD_SIZE   0x68u

#define CARS_A      0x4b2fc0u
#define CARS_B      0x4c10e8u
#define CAR_REC     0x70u

#define FN_CAR_CONST 0x4253c0u
#define SND_START_VOL 0x452540u
#define SND_START   0x452580u
#define SND_STOP    0x452760u
#define SND_DIST    0x4527b0u
#define SND_VOL     0x452800u
#define SND_POS     0x452b70u

#define TICKS       15.0

#ifdef N2_TEST
#define n2_log(x) log(x)
#else
typedef double (__cdecl *pb_dfn)(double);
#define n2_log(x) (((pb_dfn)0x45ca04u)(x))
#endif

typedef struct {
    uint32_t a, b, live, n, size, mat;   /* sets, entries, size, matrix offset */
} pool_t;

static const pool_t POOL_A = {0x4c01e8u, 0x4c0728u, 0x4c42b0u, 16, 0x54, 0x30};
static const pool_t POOL_B = {0x4bab98u, 0x4ba198u, 0x4c50f8u, 32, 0x50, 0x2c};
static const pool_t POOL_C = {0x4b9b88u, 0x4b9e88u, 0x49c788u, 32, 0x18, 0};
static const pool_t POOL_D = {0x4c1520u, 0x4c14a8u, 0x49c710u, 6, 0x14, 0};
static const pool_t POOL_E = {0x4c0f28u, 0x4c0d68u, 0x49ca90u, 8, 0x38, 8};
static const pool_t SPARKS = {0x4b6788u, 0x4b3388u, 0x499310u, 256, 0x34, 0};
#define CAM_A   0x4c1470u
#define CAM_B   0x4c1598u
#define CAM     0x46de30u

/* the count globals of the pools, set from the frame's counts in a race replay */
static const uint32_t POOL_COUNT[6] = {0x4c42a4u, 0x4c42a8u, 0x49930cu, 0x49ca8cu, 0x4a3a80u, 0x4a3a78u};

static uint32_t fbits(double v) { float f = (float)v; uint32_t u; memcpy(&u, &f, 4); return u; }
static void put_raw(uint32_t dst, uint32_t src) { n2_put_u32(dst, n2_u32(src)); }

/* 0x4145e0 on a float matrix in memory (uses columns 0 and 1) */
static void orth_at(uint32_t a)
{
    double M[9];
    int i;
    for (i = 0; i < 9; i++)
        M[i] = n2_f32(a + 4u * (uint32_t)i);
    n2_orthonormalize(M);
    for (i = 0; i < 9; i++)
        n2_put_f32(a + 4u * (uint32_t)i, M[i]);
}

/* 0x414900(a, b, out, t): a * (1 - t) + b * t per element, then 0x4145e0 */
static void rot_blend(uint32_t a, uint32_t b, uint32_t out, double t)
{
    double M[9], u = 1.0 - t;
    int i;
    for (i = 0; i < 9; i++)
        M[i] = F(n2_f32(b + 4u * (uint32_t)i) * t + n2_f32(a + 4u * (uint32_t)i) * u);
    n2_orthonormalize(M);
    for (i = 0; i < 9; i++)
        n2_put_f32(out + 4u * (uint32_t)i, M[i]);
}

/* ---- decoding: i16 / scale stored as a float ---- */
static double i16f(uint32_t p, double s) { return F((double)n2_i16(p) / s); }

/* six i16 (columns 0 and 1, / 16384) into the matrix at m, re-orthonormalized */
static void get_rot(uint32_t p, uint32_t m)
{
    static const uint32_t ord[6] = {0, 12, 24, 4, 16, 28};
    int i;
    for (i = 0; i < 6; i++)
        n2_put_f32(m + ord[i], i16f(p + 2u * (uint32_t)i, 16384.0));
    orth_at(m);
}

/* one frame's data at p into the record set (cars at `cars`, pools / camera at the
 * set's buffers); the frame's 8 count bytes go to cnt. Returns nothing: the next
 * frame is found from the frame header. */
static void decode(uint32_t p, uint32_t cars, int set_b, uint8_t cnt[8])
{
    int32_t n = n2_i32(G_NCARS), c, k;
    for (c = 0; c < n; c++, p += 56) {
        uint32_t r = cars + CAR_REC * (uint32_t)c;
        get_rot(p, r + 0x4c);
        n2_put_f32(r + 0x18, i16f(p + 12, 1024.0));
        n2_put_f32(r + 0x14, (double)n2_i16(p + 14));
        n2_put_f32(r + 0x10, i16f(p + 16, 1024.0));
        n2_put_f32(r + 0x1c, i16f(p + 18, 32.0));
        n2_put_f32(r + 0x20, i16f(p + 20, 16384.0));
        n2_put_f32(r + 0x0c, i16f(p + 22, 16384.0));
        n2_put_u32(r + 0x48, (uint32_t)(int32_t)n2_i16(p + 24));
        n2_put_i16(r + 0x44, n2_i16(p + 26));
        for (k = 0; k < 4; k++) {
            n2_put_f32(r + 0x34 + 4u * (uint32_t)k, i16f(p + 28 + 4u * (uint32_t)k, 1024.0));
            n2_put_f32(r + 0x24 + 4u * (uint32_t)k, i16f(p + 30 + 4u * (uint32_t)k, 1024.0));
        }
        put_raw(r + 0, p + 44);
        put_raw(r + 4, p + 48);
        put_raw(r + 8, p + 52);
    }
    for (k = 0; k < 8; k++)
        cnt[k] = n2_u8(p + (uint32_t)k);
    p += 8;
    if (n2_u32(P_MODE) != 0)
        return;
    /* pools A / B: index, kind, matrix, position */
    {
        const pool_t *pools[2] = {&POOL_A, &POOL_B};
        int q;
        for (q = 0; q < 2; q++) {
            const pool_t *P = pools[q];
            uint32_t base = set_b ? P->b : P->a;
            for (k = 0; k < cnt[q]; k++, p += 28) {
                uint32_t e = base + P->size * (uint32_t)(int32_t)n2_i16(p);
                n2_put_i16(e, n2_i16(p + 2));
                get_rot(p + 4, e + P->mat);
                put_raw(e + 0x10, p + 16);
                put_raw(e + 0x14, p + 20);
                put_raw(e + 0x18, p + 24);
            }
        }
    }
    /* pool C: index, kind, i16 / 1024, i16, 3 dwords */
    for (k = 0; k < cnt[2]; k++, p += 20) {
        uint32_t e = (set_b ? POOL_C.b : POOL_C.a) + 0x18u * (uint32_t)(int32_t)n2_i16(p);
        n2_put_i16(e, n2_i16(p + 2));
        n2_put_f32(e + 4, i16f(p + 4, 1024.0));
        n2_put_f32(e + 8, (double)n2_i16(p + 6));
        put_raw(e + 0xc, p + 8);
        put_raw(e + 0x10, p + 12);
        put_raw(e + 0x14, p + 16);
    }
    /* pool D: index, i16, 4 dwords; the entry's kind word becomes 0 */
    for (k = 0; k < cnt[3]; k++, p += 20) {
        uint32_t e = (set_b ? POOL_D.b : POOL_D.a) + 0x14u * (uint32_t)(int32_t)n2_i16(p);
        n2_put_i16(e, 0);
        n2_put_i16(e + 2, n2_i16(p + 2));
        put_raw(e + 4, p + 4);
        put_raw(e + 8, p + 8);
        put_raw(e + 0xc, p + 12);
        put_raw(e + 0x10, p + 16);
    }
    /* pool E: index, i16, matrix, dword; kind word 1 */
    for (k = 0; k < cnt[4]; k++, p += 20) {
        uint32_t e = (set_b ? POOL_E.b : POOL_E.a) + 0x38u * (uint32_t)(int32_t)n2_i16(p);
        n2_put_i16(e, 1);
        n2_put_i16(e + 2, n2_i16(p + 2));
        get_rot(p + 4, e + 8);
        put_raw(e + 4, p + 16);
    }
    /* sparks: index, kind, 9 dwords */
    for (k = 0; k < cnt[5]; k++, p += 40) {
        uint32_t e = (set_b ? SPARKS.b : SPARKS.a) + 0x34u * (uint32_t)(int32_t)n2_i16(p);
        static const uint32_t off[9] = {0x30, 0x2c, 0x28, 4, 8, 0xc, 0x10, 0x14, 0x18};
        int i;
        n2_put_i16(e, n2_i16(p + 2));
        for (i = 0; i < 9; i++)
            put_raw(e + off[i], p + 4 + 4u * (uint32_t)i);
    }
    /* camera: i16 (as a dword), 2 bytes, matrix, position */
    if (cnt[6]) {
        uint32_t e = set_b ? CAM_B : CAM_A;
        n2_put_u32(e, (uint32_t)(int32_t)n2_i16(p));
        get_rot(p + 4, e + 0x10);
        put_raw(e + 4, p + 16);
        put_raw(e + 8, p + 20);
        put_raw(e + 0xc, p + 24);
    }
}

/* blend weights */
typedef struct { double w, u, t; } wt_t;
static double mix(const wt_t *k, uint32_t a, uint32_t b) { return F(n2_f32(b) * k->w + n2_f32(a) * k->u); }
static void put_mix(const wt_t *k, uint32_t dst, uint32_t a, uint32_t b) { n2_put_f32(dst, mix(k, a, b)); }

/* 0x416420 (the next point is idx + 1 without wrap-around); road_param as race_ai.c */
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

static double road_distance(double x, double y, double z, int idx)
{
    uint32_t a = n2_u32(ROAD_BASE) + ROAD_SIZE * (uint32_t)idx;
    double d0, d1, t, s0;
    road_param(x, y, z, a, a + ROAD_SIZE, &d0, &d1, &t);
    s0 = n2_f32(a + 0x30);
    return F((n2_f32(a + ROAD_SIZE + 0x30) - s0) * t + s0);
}

/* the nearest road point in x / z: the first one, then each strictly nearer one (a
 * NaN distance also takes the point). With no road points the original keeps a
 * stack slot's old value; *best is kept then. */
static void nearest_road(double x, double z, int *best)
{
    uint32_t r = n2_u32(ROAD_BASE);
    double bd = 0.0;
    int i;
    for (i = 0; i < n2_i32(ROAD_COUNT); i++, r += ROAD_SIZE) {
        double dx = F(n2_f32(r) - x), dz = F(n2_f32(r + 8) - z), d = F(dx * dx + dz * dz);
        if (i == 0 || !(d >= bd)) {
            *best = i;
            bd = d;
        }
    }
}

/* one car: blend of A and B records into the car */
static void blend_car(const wt_t *k, uint32_t car, uint32_t A, uint32_t B, int mode, int *best)
{
    double vx, vy, vz, x, y, z;
    int i, seg;
    rot_blend(A + 0x4c, B + 0x4c, car + 0xf0, k->t);
    put_mix(k, car + 0xac, A + 0, B + 0);
    put_raw(car + 0x22c, A + 0x20);
    put_mix(k, car + 0xb0, A + 4, B + 4);
    put_mix(k, car + 0xb4, A + 8, B + 8);
    put_mix(k, car + 0x17c, A + 0x18, B + 0x18);
    put_mix(k, car + 0x224, A + 0x14, B + 0x14);
    put_mix(k, car + 0x278, A + 0x10, B + 0x10);
    put_mix(k, car + 0x1a8, A + 0x1c, B + 0x1c);
    if (mode == 1) {
        uint32_t v = (uint32_t)(int32_t)n2_i16(A + 0x44);
        n2_put_u32(car + 8, v);
        n2_put_u32(car + 0xc, v);
    }
    put_mix(k, car + 0x90, A + 0xc, B + 0xc);
    n2_put_u32(car + 0xa8, (n2_u32(car + 0xa8) & ~0xfu) | n2_u32(A + 0x48));
    {
        double s = n2_f32(car + 0x90), o = n2_f32(car + 0x94);
        if (!(s == o || s != s || o != o)) {        /* fcomp + C3 test: NaN skips too */
            uint32_t a[1];
            n2_put_u32(car + 0x94, n2_u32(car + 0x90));
            a[0] = n2_u32(car);
            n2_fx(FN_CAR_CONST, 1, a);
        }
    }
    for (i = 0; i < 4; i++) {
        put_mix(k, car + 0x190 + 4u * (uint32_t)i, A + 0x34 + 4u * (uint32_t)i, B + 0x34 + 4u * (uint32_t)i);
        put_mix(k, car + 0x154 + 4u * (uint32_t)i, A + 0x24 + 4u * (uint32_t)i, B + 0x24 + 4u * (uint32_t)i);
    }
    /* velocity from the two frames, 1/15 s apart: (B - A) * 1.5 per 1/10 s */
    vx = F((n2_f32(B + 0) - n2_f32(A + 0)) * 1.5);
    vy = F((n2_f32(B + 4) - n2_f32(A + 4)) * 1.5);
    vz = F((n2_f32(B + 8) - n2_f32(A + 8)) * 1.5);
    n2_put_f32(car + 0x114, vx);
    n2_put_f32(car + 0x118, vy);
    n2_put_f32(car + 0x11c, vz);
    n2_put_f32(car + 0x238, sqrt((vx * vx + vy * vy) + vz * vz));
    x = n2_f32(car + 0xac); y = n2_f32(car + 0xb0); z = n2_f32(car + 0xb4);
    nearest_road(x, z, best);
    seg = n2_road_segment((float)x, (float)y, (float)z, *best);
    n2_put_u32(car + 0xec, (uint32_t)seg);
    n2_put_f32(car + 0x414, n2_road_offset(x, y, z, seg));
    seg = n2_i32(car + 0xec);
    n2_put_f32(car + 0x30, road_distance(x, y, z, seg));
}

/* pools A / B / E: blend (matrix at P->mat) or copy A's entry */
static void blend_mat_pool(const wt_t *k, const pool_t *P)
{
    uint32_t j;
    for (j = 0; j < P->n; j++) {
        uint32_t a = P->a + P->size * j, b = P->b + P->size * j, l = P->live + P->size * j;
        int16_t kind = n2_i16(a);
        if (kind < 0)
            continue;
        if (kind != n2_i16(b)) {
            n2_copy(l, a, P->size);
            continue;
        }
        n2_put_i16(l, kind);
        if (P == &POOL_E) {
            n2_put_i16(l + 2, n2_i16(a + 2));
            put_mix(k, l + 4, a + 4, b + 4);
        } else {
            put_mix(k, l + 0x10, a + 0x10, b + 0x10);
            put_mix(k, l + 0x14, a + 0x14, b + 0x14);
            put_mix(k, l + 0x18, a + 0x18, b + 0x18);
        }
        rot_blend(a + P->mat, b + P->mat, l + P->mat, k->t);
    }
}

static void blend_pools(const wt_t *k)
{
    uint32_t j;
    blend_mat_pool(k, &POOL_A);
    blend_mat_pool(k, &POOL_B);
    for (j = 0; j < POOL_C.n; j++) {
        uint32_t a = POOL_C.a + 0x18u * j, b = POOL_C.b + 0x18u * j, l = POOL_C.live + 0x18u * j;
        int16_t kind = n2_i16(a);
        if (kind < 0)
            continue;
        if (kind != n2_i16(b)) {
            n2_copy(l, a, 0x18);
            continue;
        }
        n2_put_i16(l, kind);
        put_raw(l + 0xc, a + 0xc);
        put_raw(l + 0x10, a + 0x10);
        put_raw(l + 0x14, a + 0x14);
        put_mix(k, l + 4, a + 4, b + 4);
        put_raw(l + 8, a + 8);
    }
    for (j = 0; j < POOL_D.n; j++) {
        uint32_t a = POOL_D.a + 0x14u * j, b = POOL_D.b + 0x14u * j, l = POOL_D.live + 0x14u * j;
        int16_t kind = n2_i16(a);
        int i;
        if (kind < 0)
            continue;
        if (kind != n2_i16(b)) {
            n2_copy(l, a, 0x14);
            continue;
        }
        n2_put_i16(l, kind);
        n2_put_i16(l + 2, n2_i16(a + 2));
        for (i = 1; i <= 4; i++)
            put_mix(k, l + 4u * (uint32_t)i, a + 4u * (uint32_t)i, b + 4u * (uint32_t)i);
    }
    blend_mat_pool(k, &POOL_E);
    for (j = 0; j < SPARKS.n; j++) {
        uint32_t a = SPARKS.a + 0x34u * j, b = SPARKS.b + 0x34u * j, l = SPARKS.live + 0x34u * j;
        int16_t kind = n2_i16(a);
        int i;
        if (kind == 0)
            continue;
        if (kind != n2_i16(b)) {
            n2_copy(l, a, 0x34);
            continue;
        }
        n2_put_i16(l, kind);
        put_raw(l + 0x30, a + 0x28);        /* sic: +0x28 of the record into +0x30 */
        put_mix(k, l + 0x2c, a + 0x2c, b + 0x2c);
        for (i = 1; i <= 6; i++)
            put_mix(k, l + 4u * (uint32_t)i, a + 4u * (uint32_t)i, b + 4u * (uint32_t)i);
    }
}

/* the pools' entries all free (kind -1, sparks 0) in the three sets, counts 0 */
static void clear_pools(void)
{
    const pool_t *pools[5] = {&POOL_A, &POOL_B, &POOL_C, &POOL_D, &POOL_E};
    int q;
    uint32_t j;
    for (q = 0; q < 5; q++) {
        const pool_t *P = pools[q];
        for (j = 0; j < P->n; j++) {
            n2_put_i16(P->b + P->size * j, -1);
            n2_put_i16(P->a + P->size * j, -1);
            n2_put_i16(P->live + P->size * j, -1);
        }
        n2_put_u32(POOL_COUNT[q], 0);
    }
    for (j = 0; j < SPARKS.n; j++) {
        n2_put_i16(SPARKS.b + 0x34u * j, 0);
        n2_put_i16(SPARKS.a + 0x34u * j, 0);
        n2_put_i16(SPARKS.live + 0x34u * j, 0);
    }
    n2_put_u32(POOL_COUNT[5], 0);
}

static void put_clock_tick(uint32_t tick)
{
    n2_put_f64(P_CLOCK, (double)tick / TICKS);
}

N2_API void __cdecl n2_playback_frame(void)
{
    uint32_t t, p, last, mode;
    uint8_t ca[8], cb[8];
    wt_t k;
    int32_t c;
    int best = 0;

    if (n2_u32(P_NONE))
        return;
    t = (uint32_t)n2_ftol(n2_f64(P_CLOCK) * TICKS);
    if (t < n2_u32(P_FIRST)) {
        t = n2_u32(P_FIRST);
        put_clock_tick(t);
    }
    last = n2_u32(P_LAST);
    if (t >= last) {
        t = last - 1;
        n2_put_u32(P_END, 1);
        put_clock_tick(t);
    } else if (n2_u32(P_MODE) == 0)
        n2_put_u32(P_END, 0);

    /* seek: forward while the frame is before the tick, back while after it */
    p = n2_u32(P_FRAME);
    if (n2_u32(p) < t) {
        for (;;) {
            uint32_t sz = n2_u16(p + 6);
            p += sz;
            if (!sz || n2_u32(p) >= t)
                break;
        }
    }
    if (n2_u32(p) > t) {
        for (;;) {
            uint32_t sz = n2_u16(p + 4);
            p -= sz;
            if (!sz || n2_u32(p) <= t)
                break;
        }
    }
    n2_put_u32(P_TICK, t);
    n2_put_u32(P_FRAME, p);

    if (n2_u32(P_MODE) == 0)
        clear_pools();
    decode(p + 8, CARS_A, 0, ca);
    decode(n2_u32(P_FRAME) + n2_u16(n2_u32(P_FRAME) + 6) + 8, CARS_B, 1, cb);
    if (n2_u32(P_MODE) == 0) {
        int q;
        for (q = 0; q < 6; q++)
            n2_put_u32(POOL_COUNT[q], ca[q]);
    }

    k.w = F(n2_f64(P_CLOCK) * TICKS - (double)t);
    k.t = k.w;
    k.u = F(1.0 - k.w);
    for (c = 0; c < n2_i32(G_NCARS); c++) {
        uint32_t car;
        mode = n2_u32(P_MODE);
        car = CARS + CAR_SIZE * (uint32_t)c + (mode ? CAR_SIZE : 0u);
        blend_car(&k, car, CARS_A + CAR_REC * (uint32_t)c, CARS_B + CAR_REC * (uint32_t)c, (int)mode, &best);
    }
    if (n2_u32(P_MODE) == 0) {
        blend_pools(&k);
        if (ca[6]) {
            put_mix(&k, CAM + 4, CAM_A + 4, CAM_B + 4);
            put_mix(&k, CAM + 8, CAM_A + 8, CAM_B + 8);
            put_raw(CAM, CAM_A);
            put_mix(&k, CAM + 0xc, CAM_A + 0xc, CAM_B + 0xc);
            rot_blend(CAM_A + 0x10, CAM_B + 0x10, CAM + 0x10, k.t);
        }
        n2_playback_skids();
        n2_playback_clouds();
        n2_playback_objects();
        n2_playback_sounds();
    }
    n2_copy(P_CLOCK_OLD, P_CLOCK, 8);
}

/* ---- event players ---- */

/* the event cursor: from index i at p (record size sz), back while the event is after
 * the clock, then forward while the next one is before it (or NaN), at most to n; the
 * index is clamped to n - 1 (the pointer is not). */
static void seek_events(uint32_t base, uint32_t sz, uint32_t n, uint32_t *pi, uint32_t *pp, double clock)
{
    uint32_t i = *pi, p = base + sz * i;
    if (n2_f32(p) > clock) {
        while (i > 0) {
            p -= sz;
            i--;
            if (!(n2_f32(p) > clock))
                break;
        }
    }
    for (;;) {
        double tn = n2_f32(p + sz);
        p += sz;
        i++;
        if (!(tn < clock || tn != tn || clock != clock) || i >= n)
            break;
    }
    if (i >= n)
        i = n - 1;
    *pi = i;
    *pp = p;
}

N2_API void __cdecl n2_playback_skids(void)
{
    uint32_t n = n2_u32(SKID_N), i, p, dst = SKID_TABLE;
    int32_t cnt;
    if (!n)
        return;
    i = n2_u32(SKID_AT);
    if (i >= n)
        i = n - 1;
    seek_events(n2_u32(SKID_PTR), 0x50, n, &i, &p, n2_f64(P_CLOCK));
    n2_put_u32(SKID_AT, i);
    cnt = (int32_t)i > 0x80 ? 0x80 : (int32_t)i;
    n2_put_u32(SKID_SHOWN, (uint32_t)cnt);
    if (!cnt)
        return;
    do {
        p -= 0x50;
        n2_copy(dst, p + 4, 0x4c);
        dst += 0x4c;
    } while (--cnt > 0);
}

N2_API void __cdecl n2_playback_clouds(void)
{
    uint32_t n = n2_u32(CLOUD_N), i, p, e = CLOUD_POOL;
    int32_t cnt;
    double clock = n2_f64(P_CLOCK);
    if (!n)
        return;
    i = n2_u32(CLOUD_AT);
    seek_events(n2_u32(CLOUD_PTR), 0x28, n, &i, &p, clock);
    n2_put_u32(CLOUD_AT, i);
    cnt = (int32_t)i;
    n2_put_u32(CLOUD_SHOWN, 0);
    do {
        double age, life, rem, s, rate;
        p -= 0x28;
        age = F(clock - n2_f32(p));
        if (age < 0.0 || age != age)
            continue;
        put_raw(e + 0x24, p + 4);
        life = n2_f32(p + 4);
        rem = F(life - age);
        if (!(rem > 0.0)) {
            if (rem < -5.0 || rem != rem)
                return;
            continue;
        }
        n2_put_f32(e + 0x20, rem);
        s = F(n2_log(age - -1.0) * 0.5);
        n2_put_f32(e + 4, s * n2_f32(p + 0x14) + n2_f32(p + 8));
        n2_put_f32(e + 0xc, s * n2_f32(p + 0x1c) + n2_f32(p + 0x10));
        n2_put_f32(e + 8, (n2_f32(p + 0x18) - age * -3.0) * s + n2_f32(p + 0xc));
        n2_put_f32(e + 0x28, (double)n2_i16(p + 0x20) / 4096.0);
        rate = F((double)n2_i16(p + 0x22) / 4096.0);
        n2_put_f32(e + 0x2c, rate);
        n2_put_f32(e + 0x28, n2_fmod(age * rate + n2_f32(e + 0x28), n2_f32(G_ROT_MAX)));
        n2_put_f32(e + 0x1c, (double)n2_i16(p + 0x24) / 256.0);
        n2_put_i16(e, 1);
        n2_put_i16(e + 2, n2_i16(p + 0x26));
        e += 0x30;
        n2_put_u32(CLOUD_SHOWN, n2_u32(CLOUD_SHOWN) + 1);
        if (n2_u32(CLOUD_SHOWN) == 0x100)
            return;
    } while (--cnt > 0);
}

N2_API void __cdecl n2_playback_objects(void)
{
    uint32_t n = n2_u32(OBJ_N), p;
    double clock = n2_f64(P_CLOCK);
    if (!n)
        return;
    p = n2_u32(OBJ_PTR);
    n2_put_u32(OBJ_A_N, 0);
    n2_put_u32(OBJ_B_N, 0);
    if (n2_f32(p) > clock)
        return;
    for (;;) {
        int type = n2_i16(p + 4), idx = n2_i16(p + 6);
        double age = F(clock - n2_f32(p));
        switch (type) {
        case 1:
        case 2: {               /* 0x48-byte entry: type - 1, position, age, matrix */
            uint32_t e = OBJ_A + 0x48u * (uint32_t)idx;
            static const uint32_t ord[6] = {0x24, 0x30, 0x3c, 0x28, 0x34, 0x40};
            int i;
            n2_put_u32(OBJ_A_N, n2_u32(OBJ_A_N) + 1);
            n2_put_i16(e, (int16_t)(type - 1));
            n2_put_f32(e + 0x20, age);
            put_raw(e + 0x14, p + 8);
            put_raw(e + 0x18, p + 0xc);
            put_raw(e + 0x1c, p + 0x10);
            for (i = 0; i < 6; i++)
                n2_put_f32(e + ord[i], i16f(p + 0x14 + 2u * (uint32_t)i, 16384.0));
            orth_at(e + 0x24);
            break;
        }
        case 3: {               /* 0x40-byte entry: 0, position, age, matrix */
            uint32_t e = OBJ_B + 0x40u * (uint32_t)idx;
            static const uint32_t ord[6] = {0x1c, 0x28, 0x34, 0x20, 0x2c, 0x38};
            int i;
            n2_put_u32(OBJ_B_N, n2_u32(OBJ_B_N) + 1);
            n2_put_i16(e, 0);
            n2_put_f32(e + 0x18, age);
            put_raw(e + 0xc, p + 8);
            put_raw(e + 0x10, p + 0xc);
            put_raw(e + 0x14, p + 0x10);
            for (i = 0; i < 6; i++)
                n2_put_f32(e + ord[i], i16f(p + 0x14 + 2u * (uint32_t)i, 16384.0));
            orth_at(e + 0x1c);
            break;
        }
        case -1:
        case -2:
            n2_put_i16(OBJ_A + 0x48u * (uint32_t)idx, -1);
            n2_put_u32(OBJ_A_N, n2_u32(OBJ_A_N) - 1);
            break;
        case -3:
            n2_put_i16(OBJ_B + 0x40u * (uint32_t)idx, -1);
            n2_put_u32(OBJ_B_N, n2_u32(OBJ_B_N) - 1);
            break;
        default:
            break;
        }
        p += 0x20;
        if ((int32_t)--n <= 0)
            return;
        if (n2_f32(p) > clock)
            return;
    }
}

N2_API void __cdecl n2_playback_sounds(void)
{
    uint32_t n = n2_u32(SND_N), p, j, a[7];
    double clock = n2_f64(P_CLOCK), old = n2_f64(P_CLOCK_OLD);
    if (!n)
        return;
    for (j = 0; j < 32; j++)
        n2_put_i16(SND_CH + 6u * j + 2, -1);
    p = n2_u32(SND_PTR);
    do {
        double t = n2_f32(p);
        int nan = t != t || clock != clock;
        if (n2_i16(p + 4) != 0) {
            /* channel event: the channel's sound and car */
            if (!(t > clock) || nan) {
                uint32_t ch = SND_CH + 6u * (uint32_t)(int32_t)n2_i16(p + 8);
                n2_put_i16(ch + 2, n2_i16(p + 6));
                n2_put_i16(ch + 4, n2_i16(p + 0xa));
            }
            p += 0xc;
            continue;
        }
        {
            int nan_old = t != t || old != old, play;
            /* the clock passed the event since the last frame, either way */
            if (!(t > clock && !nan) && t > old && !nan_old)
                play = 1;
            else
                play = !(t < clock || nan) && (t < old || nan_old);
            if (play) {
                int32_t voice;
                a[0] = (uint32_t)(int32_t)n2_i16(p + 6); a[1] = 0; a[2] = 2;
                voice = (int32_t)n2_fx(SND_START, 3, a);
                if (voice >= 0) {
                    a[0] = (uint32_t)voice;
                    a[1] = n2_u32(p + 0xc); a[2] = n2_u32(p + 0x10); a[3] = n2_u32(p + 0x14);
                    a[4] = a[5] = a[6] = 0;
                    n2_fx(SND_POS, 7, a);
                    a[1] = fbits((double)n2_i16(p + 0xa) / 4096.0);
                    n2_fx(SND_VOL, 2, a);
                    a[1] = fbits((double)n2_i16(p + 8));
                    n2_fx(SND_DIST, 2, a);
                }
            }
        }
        p += 0x18;
    } while (--n);
    for (j = 0; j < 32; j++) {
        uint32_t ch = SND_CH + 6u * j;
        int16_t v;
        if (n2_i16(ch) < 0 && n2_i16(ch + 2) >= 0) {
            a[0] = (uint32_t)(int32_t)n2_i16(ch + 2); a[1] = 1; a[2] = 2; a[3] = 0x3f800000u;
            v = (int16_t)n2_fx(SND_START_VOL, 4, a);
            n2_put_i16(ch, v);
            if (v >= 0) {
                a[0] = (uint32_t)(int32_t)v; a[1] = 0x42700000u;     /* 60.0f */
                n2_fx(SND_DIST, 2, a);
            }
        }
        v = n2_i16(ch);
        if (v < 0)
            continue;
        if (n2_i16(ch + 2) >= 0) {
            uint32_t car = CARS + CAR_SIZE * (uint32_t)(int32_t)n2_i16(ch + 4);
            a[0] = (uint32_t)(int32_t)v;
            a[1] = n2_u32(car + 0xac); a[2] = n2_u32(car + 0xb0); a[3] = n2_u32(car + 0xb4);
            a[4] = a[5] = a[6] = 0;
            n2_fx(SND_POS, 7, a);
        } else {
            a[0] = (uint32_t)(int32_t)v;
            n2_fx(SND_STOP, 1, a);
            n2_put_i16(ch, -1);
        }
    }
}

/* ---- start ---- */

static void copy_str(uint32_t dst, uint32_t src)
{
    uint8_t ch;
    do {
        ch = n2_u8(src++);
        n2_put_u8(dst++, ch);
    } while (ch);
}

N2_API void __cdecl n2_playback_parse(uint32_t size)
{
    uint32_t f = n2_u32(P_FILE), p, end, i, nd, view = n2_u32(0x4bbd88u);
    uint32_t skid = 0, cloud = 0, obj = 0, snd = 0, shot = 0, main = 0;
    int32_t n;
    n2_put_u32(P_NFRAMES, n2_u32(f));
    n2_put_u32(SKID_N, n2_u32(f + 4));
    n2_put_u32(CLOUD_N, n2_u32(f + 8));
    n2_put_u32(OBJ_N, n2_u32(f + 12));
    n2_put_u32(SND_N, n2_u32(f + 16));
    n2_put_u32(SHOT_N, n2_u32(f + 20));
    n2_put_u32(0x4b2d98u, n2_u16(f + 0x38));
    n2_put_u32(0x4b2dccu, n2_u16(f + 0x3a));
    n2_put_u32(0x4b2fb4u, n2_u16(f + 0x3c));
    nd = n2_u16(f + 0x3e);
    n2_put_u32(0x4c66ccu, nd);
    p = f + 0x58;
    for (i = 0; i < nd; i++, p += 48) {          /* drivers: 48 bytes each */
        uint32_t d = 0x4c5b2cu + 0x174u * i;
        copy_str(d + 0x38, p);                   /* name */
        copy_str(d, p + 18);                     /* car code */
        if (!(view == 2 && i == 0))
            n2_put_u32(d + 0xc, n2_u16(p + 32));
        n2_put_i16(d + 0x92, n2_i16(p + 34));
        put_raw(d + 0x158, p + 36);
        put_raw(d + 0x15c, p + 40);
    }
    end = f + size;
    while (p < end) {                            /* chunks: tag, size (counts itself) */
        uint32_t tag = n2_u32(p);
        p += 4;
        switch (tag) {
        case 0x4d41494eu: main = p + 4; break;   /* NIAM */
        case 0x43555453u: shot = p + 4; break;   /* STUC */
        case 0x53505552u: skid = p + 4; break;   /* RUPS */
        case 0x534e4421u: snd = p + 4; break;    /* !DNS */
        case 0x53544154u: obj = p + 4; break;    /* TATS */
        case 0x574f4c4bu: cloud = p + 4; break;  /* KLOW */
        default: break;
        }
        p += n2_u32(p);
    }
    n2_put_u32(P_FRAMES0, main);
    n2_put_u32(SKID_PTR, skid);
    n2_put_u32(CLOUD_PTR, cloud);
    n2_put_u32(OBJ_PTR, obj);
    n2_put_u32(SND_PTR, snd);
    n2_put_u32(SHOT_PTR, shot);
    if (!skid) n2_put_u32(SKID_N, 0);
    if (!cloud) n2_put_u32(CLOUD_N, 0);
    if (!obj) n2_put_u32(OBJ_N, 0);
    if (!snd) n2_put_u32(SND_N, 0);
    if (!shot) n2_put_u32(SHOT_N, 0);
    n2_put_u32(P_FIRST, n2_u32(main));
    p = main;
    for (n = n2_i32(P_NFRAMES) - 1; n > 0; n--)
        p += n2_u16(p + 6);
    n2_put_u32(P_LAST, n2_u32(p));
    /* camera shots: 64 bytes in the file, 0x88 in memory */
    p = shot;
    for (n = n2_i32(SHOT_N); n > 0; n--, p += 0x40) {
        static const uint32_t ord1[6] = {0x20, 0x2c, 0x38, 0x24, 0x30, 0x3c};
        static const uint32_t ord2[6] = {0x44, 0x50, 0x5c, 0x48, 0x54, 0x60};
        uint32_t e = SHOTS + 0x88u * (uint32_t)(n2_i32(SHOT_N) - n) + 0x1c;   /* e = shot + 0x1c */
        int k;
        n2_put_u32(e - 4, (uint32_t)(int32_t)n2_i16(p));
        n2_put_u32(e, (uint32_t)(int32_t)n2_i16(p + 2));
        n2_put_u32(e + 4, (uint32_t)(int32_t)n2_i16(p + 4));
        for (k = 0; k < 6; k++) {
            n2_put_f32(e + ord1[k], i16f(p + 8 + 2u * (uint32_t)k, 16384.0));
            n2_put_f32(e + ord2[k], i16f(p + 0x14 + 2u * (uint32_t)k, 16384.0));
        }
        orth_at(e + 0x20);
        orth_at(e + 0x44);
        n2_put_f64(e - 0x1c, n2_f32(p + 0x20));
        n2_put_f64(e - 0x14, n2_f32(p + 0x24));
        for (k = 0; k < 6; k++)
            put_raw(e + 8 + 4u * (uint32_t)k, p + 0x28 + 4u * (uint32_t)k);
    }
}

N2_API void __cdecl n2_playback_reset(void)
{
    n2_put_u32(P_FRAME, n2_u32(P_FRAMES0));
    n2_put_u32(P_TICK, 0);
    n2_put_u32(SKID_AT, 0);
    n2_put_u32(CLOUD_AT, 0);
    n2_put_f64(P_CLOCK, 0.0);
    n2_put_f64(P_CLOCK_OLD, 0.0);
}

/* recorder state (recorder.c) */
#define REC_BASE      0x4b335cu
#define REC_PTR       0x4bbd80u
#define REC_FRAMES    0x4bbd7cu
#define REC_LAST_SIZE 0x4bb5a8u
#define REC_CLOCK     0x4b3378u
#define REC_WRITTEN   0x4c15d4u
#define REC_LAP_SIZE  0x4c1468u
#define REC_HEAD      0x4bb5a0u     /* size of the header before the lap's frames */

N2_API void __cdecl n2_playback_lap_ghost(void)
{
    uint32_t base = n2_u32(REC_BASE), size = n2_u32(REC_PTR) - base, head;
    n2_put_u32(REC_LAP_SIZE, size);
    n2_put_u32(REC_WRITTEN, n2_u32(REC_WRITTEN) + size);
    n2_put_u32(base, n2_u32(REC_FRAMES));
    n2_put_u32(n2_u32(REC_HEAD) + n2_u32(REC_BASE) + 4, n2_u32(REC_WRITTEN));
    n2_put_u32(n2_u32(REC_BASE) + 0x7c, n2_u32(0x4c5c84u));
    if (n2_u32(P_NONE) != 0 || n2_u32(0x4ab8ecu) == 1) {
        uint32_t frames;
        n2_copy(n2_u32(P_FILE), n2_u32(REC_BASE), n2_u32(REC_LAP_SIZE));
        n2_put_u32(P_NONE, 0);
        frames = n2_u32(REC_FRAMES);
        n2_put_u32(P_NFRAMES, frames);
        n2_put_u32(P_LAST, frames - 1);
        n2_put_u32(P_SIZE, n2_u32(REC_LAP_SIZE));
        n2_put_u32(0x4ba190u, 1);
        n2_put_u32(P_FRAMES0, n2_u32(REC_HEAD) + n2_u32(P_FILE) + 8);
        n2_copy(CARS + CAR_SIZE, CARS, CAR_SIZE);
        n2_put_u32(CARS + CAR_SIZE, 1);
        n2_copy(0x4c5ca0u, 0x4c5b2cu, 0x174);
        n2_put_i16(0x4c5d32u, 2);
    }
    head = n2_u32(REC_HEAD);
    n2_put_f64(P_CLOCK, 0.0);
    n2_put_f64(P_CLOCK_OLD, 0.0);
    n2_put_u32(P_TICK, 0);
    n2_put_u32(P_END, 0);
    n2_put_f64(REC_CLOCK, 0.0);
    n2_put_u32(REC_FRAMES, 0);
    n2_put_u32(REC_LAST_SIZE, 0);
    n2_put_u32(P_FRAME, n2_u32(P_FRAMES0));
    n2_put_u32(REC_PTR, head + n2_u32(REC_BASE) + 8);
    n2_put_u32(REC_LAP_SIZE, head + 8);
}

/* ---- loaders ---- */

/* the six header counts, also cleared by the ghost loader */
static const uint32_t HEAD_COUNTS[6] = {P_NFRAMES, SKID_N, CLOUD_N, OBJ_N, SND_N, SHOT_N};

N2_API int __cdecl n2_playback_open(uint32_t path, int32_t kind)
{
    uint32_t a[4], h, size, buf, got;
    n2_put_u32(0x4bbd88u, (uint32_t)kind);
    n2_put_u32(0x4ab848u, 0x3f800000u);
    n2_put_u32(P_MODE, 0);
    n2_put_u32(P_NONE, 0);
    copy_str(0x4c15e0u, path);
    a[0] = path;
    h = n2_fx(0x41e1c0u, 1, a);                  /* open through the game's files */
    if (!h)
        return 0;
    size = n2_u32(h + 0xc);
    if (!size)
        return 0;
    a[0] = size;
    buf = n2_fx(0x44a8f0u, 1, a);                /* heap block */
    n2_put_u32(P_FILE, buf);
    if (!buf) {
        a[0] = h;
        n2_fx(0x41e6d0u, 1, a);
        return 0;
    }
    a[0] = buf; a[1] = size; a[2] = h;
    got = n2_fx(0x41e590u, 3, a);                /* read the whole file */
    a[0] = h;
    n2_fx(0x41e6d0u, 1, a);
    if (got != size) {
        a[0] = n2_u32(P_FILE);
        n2_fx(0x44a910u, 1, a);
        return 0;
    }
    n2_playback_parse(size);
    n2_fx(0x451330u, 0, a);                      /* presentation set-up before the level */
    a[0] = 1;
    n2_fx(0x450380u, 1, a);
    n2_fx(0x451ac0u, 0, a);
    copy_str(0x4bbda0u, buf + 0x28);             /* the level name */
    return 1;
}

N2_API int __cdecl n2_playback_load_ghost(uint32_t path, uint32_t find_data)
{
    uint32_t a[4], h, size, buf, fp, got, p, end, main = 0, i;
    for (i = 0; i < 6; i++)
        n2_put_u32(HEAD_COUNTS[i], 0);
    n2_put_u32(P_TICK, 0);
    n2_put_u32(SKID_AT, 0);
    n2_put_u32(CLOUD_AT, 0);
    n2_put_u32(P_LAST, 0);
    n2_put_u32(P_FIRST, 0);
    copy_str(0x4c0c68u, path);
    n2_put_u32(P_END, 0);
    /* the ghost (car 1, driver 1) starts as a copy of the player */
    n2_copy(CARS + CAR_SIZE, CARS, CAR_SIZE);
    n2_copy(0x4c5ca0u, 0x4c5b2cu, 0x174);
    n2_put_u32(CARS + CAR_SIZE, 1);
    n2_put_i16(0x4c5d32u, 2);
    n2_put_u32(0x4ac058u, 0);
    n2_put_f64(P_CLOCK, 0.0);
    n2_put_f64(P_CLOCK_OLD, 0.0);
    n2_put_u32(P_NONE, 0);
    n2_put_u32(0x4ba190u, 0);
    a[0] = path; a[1] = find_data;
    h = n2_fx(0x4680fcu, 2, a);                  /* FindFirstFileA */
    if (h == 0xffffffffu) {
        size = 0;
    } else {
        a[0] = h;
        n2_fx(0x468104u, 1, a);                  /* FindClose */
        size = n2_u32(find_data + 0x20);         /* nFileSizeLow */
    }
    n2_put_u32(P_SIZE, size);
    a[0] = size > 0x80000u ? size : 0x80000u;
    buf = n2_fx(0x44a8f0u, 1, a);
    n2_put_u32(P_FILE, buf);
    if (!buf)
        return 0;
    if (!size) {
        n2_put_u32(P_NONE, 1);
        return 0;
    }
    a[0] = path; a[1] = 0x46b924u;               /* "rb" */
    fp = n2_fx(0x45c250u, 2, a);
    a[0] = n2_u32(P_FILE); a[1] = 1; a[2] = size; a[3] = fp;
    got = n2_fx(0x45c0e0u, 4, a);
    a[0] = fp;
    n2_fx(0x45c060u, 1, a);
    if (got != size) {
        n2_put_u32(P_NONE, 1);
        return 0;
    }
    buf = n2_u32(P_FILE);
    for (i = 0; i < 6; i++)
        n2_put_u32(HEAD_COUNTS[i], n2_u32(buf + 4 * i));
    n2_put_u32(0x4c66ccu, n2_u16(buf + 0x3e));
    if (n2_u16(buf + 0x3e) != 1 || n2_u16(buf + 0x42) != n2_u32(0x4ab894u)) {
        n2_put_u32(P_NONE, 1);                   /* one driver, same game mode */
        return 0;
    }
    p = buf + 0x58;
    copy_str(0x4c5cd8u, p);                      /* driver 1: name, car code */
    copy_str(0x4c5ca0u, p + 0x12);
    n2_put_u32(0x4c5cacu, n2_u16(p + 0x20));
    n2_put_i16(0x4c5d32u, n2_i16(p + 0x22));
    put_raw(0x4c5c84u, p + 0x24);
    put_raw(0x4c5dfcu, p + 0x28);
    a[0] = 1;
    n2_fx(0x424c50u, 1, a);                      /* car record of driver 1 */
    n2_put_i16(0x4c5bbeu, (int16_t)((n2_u8(0x4c5d32u) & 1) + 1));
    n2_put_u32(0x4ab8d0u, 1);
    p += 0x30;
    end = n2_u32(P_FILE) + size;
    while (p < end) {                            /* only the frames chunk is used */
        uint32_t tag = n2_u32(p);
        p += 4;
        if (tag == 0x4d41494eu)
            main = p + 4;
        p += n2_u32(p);
    }
    n2_put_u32(P_FRAMES0, main);
    for (i = 1; i < 6; i++)
        n2_put_u32(HEAD_COUNTS[i], 0);
    n2_put_u32(P_TICK, 0);
    n2_put_u32(SKID_AT, 0);
    n2_put_u32(CLOUD_AT, 0);
    n2_put_u32(P_FIRST, 0);
    n2_put_u32(P_FRAME, main);
    n2_put_u32(P_LAST, n2_u32(P_NFRAMES) - 1);
    return 1;
}

N2_API void __cdecl n2_playback_game_camera(void)
{
    int32_t mode = n2_i32(0x46de30u);
    if (mode < 0)
        return;
    n2_copy(0x485778u, 0x46de34u, 12);
    n2_put_u32(0x4990c0u, (uint32_t)mode);
    n2_copy(0x485784u, 0x46de40u, 36);
    n2_put_u32(0x485774u, 0x40a00000u);
    n2_put_f32(0x485770u, F(F((double)n2_i32(0x4e1a94u)) / 10.0));
    n2_put_u32(0x4c01dcu, 1);
}
