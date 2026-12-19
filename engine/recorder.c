/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - the replay recorder in C: frame 0x43a260, sound events 0x43b610 and
 * 0x43b6b0.
 *
 * Recording state (set up by the recorder start 0x43b9c0, which opens one file
 * per part and allocates one buffer per part):
 *
 *   part         FILE*      buffer base  write ptr  count      written by
 *   frames NIAM  0x4b3340   0x4b335c     0x4bbd80   0x4bbd7c   0x43a260 (this file)
 *   skids  RUPS  0x4c15d8   0x4bb5ac     0x4c01d4   0x4bbd98   0x43b820
 *   clouds KLOW  0x4c01cc   0x4b3360     0x4b3358   0x4b3350   0x43b8d0
 *   TATS         0x4c01c8   0x4c15d0     0x4bb5a4   0x4bb59c   0x43b720
 *   sounds !DNS  0x4b3354   0x4c15cc     0x4c146c   0x4b334c   0x43b610 / 0x43b6b0
 *
 * 0x4b3340 != 0 means "recording". 0x4b3378 (f64) is the recording clock: the
 * sum of the frame dts (0x4d404c) since the start. Frames are written at fixed
 * ticks of 1/15 s: frame n belongs to clock n / 15. 0x4bbd7c is the number of
 * frames written so far, 0x4bb5a8 the size of the last frame (each frame header
 * carries the size of the previous one and its own, so the file can be walked
 * both ways). 0x4c15d4 / 0x4b3370 count the bytes of the frame / sound parts that
 * went to the files.
 *
 * Each call first takes a snapshot of the live state into the "current" half of a
 * pair of buffers; 0x4bbd94 says which half is current and flips at the end of
 * every call, so the other half holds the previous call's snapshot. Before the
 * first frame (count 0) the snapshot is copied into both halves.
 *
 *   cars    8 x 0x70  0x4bb9f8 / 0x4bb678   position, +0x90, +0x278, +0x224,
 *                     +0x17c, +0x1a8, +0x22c, the 4 + 4 wheel values +0x154 / +0x190,
 *                     i16 +0x8, flags +0xa8, rotation +0xf0
 *   (race recordings only, 0x4ba188 == 0:)
 *   pool A 16 x 0x54  0x4c0728 / 0x4c01e8   from 0x4c42b0   (free: i16 < 0)
 *   pool B 32 x 0x50  0x4ba198 / 0x4bab98   from 0x4c50f8   (free: i16 < 0)
 *   pool C 32 x 0x18  0x4b9e88 / 0x4b9b88   from 0x49c788   (free: i16 < 0)
 *   pool D  6 x 0x14  0x4c14a8 / 0x4c1520   from 0x49c710   (free: i16 < 0)
 *   pool E  8 x 0x38  0x4c0d68 / 0x4c0f28   from 0x49ca90   (free: i16 < 0)
 *   sparks 256 x 0x34 0x4b3388 / 0x4b6788   from 0x499310   (free: i16 == 0)
 *   camera    0x34    0x4c1598 / 0x4c1470   driving-aid word 0x4990c0, position
 *                     0x485778, matrix 0x485784
 *   (first address: the current half while 0x4bbd94 is 0; free entries keep only
 *   their marker word.)
 *
 * Then, for every tick between the previous clock and the new one, one frame is
 * appended at the write pointer (0 = start of the buffer), interpolated between
 * the two snapshots with the weight w of the tick inside the frame (w = 1 for
 * frame 0):
 *
 *   u32 frame index, u16 size of the previous frame, u16 size of this frame
 *   per car (56 bytes, rpy.CAR): rotation columns 0 and 1 as i16 * 16384 (the
 *     matrices blended and re-orthonormalized, 0x414900), i16 +0x17c * 1024,
 *     i16 +0x224, i16 +0x278 * 1024, i16 +0x1a8 * 32 (capped at 32767), i16 +0x22c
 *     * 16384 (not blended), i16 +0x90 * 16384, i16 flags & 0xf, i16 +0x8, per wheel
 *     i16 +0x190 * 1024, i16 +0x154 * 1024, f32 position
 *   8 bytes: in a race recording the counts / state bytes 0x4c42a4, 0x4c42a8,
 *     0x49930c, 0x49ca8c, 0x4a3a80, 0x4a3a78 and 1, 0; else 8 zero bytes
 *   race recordings: one record per live entry of the pools (i16 index first),
 *     blended where the entry's marker word is the same in both snapshots, else
 *     taken from the current one; then the camera record.
 *
 * In-memory lap recording (0x4ba188 == 2) never writes to the frame file: the
 * whole lap stays in the buffer, 0x4c1468 is its size, and once that passes
 * 0x75300 bytes the recorder does nothing more (not even the half flip). In the
 * other modes the frame buffer goes to the file once it holds 0x8000 bytes or
 * more (the write pointer is then reset to 0), each event buffer once it holds
 * 0x2000 bytes or more. The event writers have no bound check of their own:
 * the per-frame flush is what keeps them inside their buffers.
 *
 * Floating point as the rest of the port: floats read as double, double
 * arithmetic in the original's order, F() where the original stores a float,
 * n2_ftol for the CRT's _ftol 0x45c030.
 */
#include "recorder.h"
#include "items_proj.h"     /* n2_orthonormalize (0x4145e0) */

#define REC_FILE      0x4b3340u
#define REC_BASE      0x4b335cu
#define REC_PTR       0x4bbd80u
#define REC_FRAMES    0x4bbd7cu
#define REC_LAST_SIZE 0x4bb5a8u
#define REC_HALF      0x4bbd94u
#define REC_CLOCK     0x4b3378u    /* f64 */
#define REC_WRITTEN   0x4c15d4u
#define REC_MODE      0x4ba188u    /* 0 race recording, 2 in-memory lap */
#define REC_LAP_SIZE  0x4c1468u
#define REC_LAP_MAX   0x75300u

#define SKID_FILE     0x4c15d8u
#define SKID_BASE     0x4bb5acu
#define SKID_PTR      0x4c01d4u
#define CLOUD_FILE    0x4c01ccu
#define CLOUD_BASE    0x4b3360u
#define CLOUD_PTR     0x4b3358u
#define TATS_FILE     0x4c01c8u
#define TATS_BASE     0x4c15d0u
#define TATS_PTR      0x4bb5a4u
#define SND_FILE      0x4b3354u
#define SND_BASE      0x4c15ccu
#define SND_PTR       0x4c146cu
#define SND_COUNT     0x4b334cu
#define SND_WRITTEN   0x4b3370u

#define G_AID         0x4990c0u
#define CAM_POS       0x485778u
#define CAM_ROT       0x485784u

#define FN_FWRITE     0x45c270u

#define TICK          0.06666666666666667   /* 1 / 15 s, the double at 0x4690e8 */

/* buffer pairs: the half that is current while 0x4bbd94 is 0, the other one */
#define CARS_A  0x4bb9f8u
#define CARS_B  0x4bb678u
#define CAR_REC 0x70u

typedef struct {
    uint32_t src, n, size, a, b;
    int zero_free;        /* free entries: i16 == 0 (sparks) instead of i16 < 0 */
} pool_t;

static const pool_t POOL_A = {0x4c42b0u, 16, 0x54, 0x4c0728u, 0x4c01e8u, 0};
static const pool_t POOL_B = {0x4c50f8u, 32, 0x50, 0x4ba198u, 0x4bab98u, 0};
static const pool_t POOL_C = {0x49c788u, 32, 0x18, 0x4b9e88u, 0x4b9b88u, 0};
static const pool_t POOL_D = {0x49c710u, 6, 0x14, 0x4c14a8u, 0x4c1520u, 0};
static const pool_t POOL_E = {0x49ca90u, 8, 0x38, 0x4c0d68u, 0x4c0f28u, 0};
static const pool_t POOL_F = {0x499310u, 256, 0x34, 0x4b3388u, 0x4b6788u, 1};
#define CAM_A   0x4c1598u
#define CAM_B   0x4c1470u
#define CAM_REC 0x34u

static uint32_t cur_of(uint32_t a, uint32_t b, uint32_t half) { return half ? b : a; }
static uint32_t prev_of(uint32_t a, uint32_t b, uint32_t half) { return half ? a : b; }

/* ---- output at a running pointer ---- */
static void w16(uint32_t *p, int v) { n2_put_i16(*p, (int16_t)v); *p += 2; }
static void w32(uint32_t *p, uint32_t v) { n2_put_u32(*p, v); *p += 4; }
static void wf(uint32_t *p, double v) { n2_put_f32(*p, v); *p += 4; }
static void wraw(uint32_t *p, uint32_t a) { w32(p, n2_u32(a)); }
static void wtol(uint32_t *p, double v) { w16(p, n2_ftol(v)); }

/* weights of the previous (u) and current (w) snapshot, floats */
typedef struct { double u, w; } blend_t;

static double mix(const blend_t *k, uint32_t prev, uint32_t cur, uint32_t o)
{
    return n2_f32(prev + o) * k->u + n2_f32(cur + o) * k->w;
}

/* 0x414900: the two 3x3 matrices blended with weight t (a * (1 - t) + b * t per
 * element, stored as floats) and re-orthonormalized by 0x4145e0 */
static void rot_blend(uint32_t a, uint32_t b, double t, double M[9])
{
    double u = 1.0 - t;
    int i;
    for (i = 0; i < 9; i++)
        M[i] = F(n2_f32(b + 4u * (uint32_t)i) * t + n2_f32(a + 4u * (uint32_t)i) * u);
    n2_orthonormalize(M);
}

static void rot_get(uint32_t a, double M[9])
{
    int i;
    for (i = 0; i < 9; i++)
        M[i] = n2_f32(a + 4u * (uint32_t)i);
}

/* columns 0 and 1 as i16 * 16384 */
static void put_rot(uint32_t *p, const double M[9])
{
    static const int ord[6] = {0, 3, 6, 1, 4, 7};
    int i;
    for (i = 0; i < 6; i++)
        wtol(p, M[ord[i]] * 16384.0);
}

/* ---- snapshots ---- */
static void snap_car(uint32_t car, uint32_t r)
{
    int k;
    n2_copy(r + 0x4c, car + 0xf0, 36);
    n2_put_u32(r + 0x00, n2_u32(car + 0xac));
    n2_put_u32(r + 0x04, n2_u32(car + 0xb0));
    n2_put_u32(r + 0x08, n2_u32(car + 0xb4));
    n2_put_u32(r + 0x18, n2_u32(car + 0x17c));
    n2_put_u32(r + 0x14, n2_u32(car + 0x224));
    n2_put_u32(r + 0x10, n2_u32(car + 0x278));
    n2_put_u32(r + 0x1c, n2_u32(car + 0x1a8));
    n2_put_u32(r + 0x20, n2_u32(car + 0x22c));
    n2_put_u32(r + 0x48, n2_u32(car + 0xa8));
    n2_put_u32(r + 0x0c, n2_u32(car + 0x90));
    n2_put_i16(r + 0x44, n2_i16(car + 0x8));
    for (k = 0; k < 4; k++) {
        n2_put_u32(r + 0x34 + 4u * (uint32_t)k, n2_u32(car + 0x190 + 4u * (uint32_t)k));
        n2_put_u32(r + 0x24 + 4u * (uint32_t)k, n2_u32(car + 0x154 + 4u * (uint32_t)k));
    }
}

static int is_live(const pool_t *P, uint32_t e)
{
    return P->zero_free ? n2_i16(e) != 0 : n2_i16(e) >= 0;
}

static void snap_pool(const pool_t *P, uint32_t half, uint32_t frames)
{
    uint32_t cur = cur_of(P->a, P->b, half), prev = prev_of(P->a, P->b, half), j;
    for (j = 0; j < P->n; j++) {
        uint32_t s = P->src + P->size * j, c = cur + P->size * j;
        if (is_live(P, s))
            n2_copy(c, s, P->size);
        else
            n2_put_i16(c, (int16_t)(P->zero_free ? 0 : -1));
        if (frames == 0)
            n2_copy(prev + P->size * j, c, P->size);
    }
}

/* ---- one frame ---- */
static void put_car(uint32_t *p, uint32_t prev, uint32_t cur, const blend_t *k)
{
    double M[9], v;
    int i;
    rot_blend(prev + 0x4c, cur + 0x4c, k->w, M);
    put_rot(p, M);
    wtol(p, mix(k, prev, cur, 0x18) * 1024.0);
    wtol(p, mix(k, prev, cur, 0x14));
    wtol(p, mix(k, prev, cur, 0x10) * 1024.0);
    v = F(mix(k, prev, cur, 0x1c) * 32.0);
    if (v > 32767.0)
        v = 32767.0;
    wtol(p, v);
    wtol(p, n2_f32(cur + 0x20) * 16384.0);
    wtol(p, mix(k, prev, cur, 0x0c) * 16384.0);
    w16(p, n2_u8(cur + 0x48) & 0xf);
    w16(p, n2_i16(cur + 0x44));
    for (i = 0; i < 4; i++) {
        wtol(p, mix(k, prev, cur, 0x34 + 4u * (uint32_t)i) * 1024.0);
        wtol(p, mix(k, prev, cur, 0x24 + 4u * (uint32_t)i) * 1024.0);
    }
    for (i = 0; i < 3; i++)
        wf(p, mix(k, prev, cur, 4u * (uint32_t)i));
}

/* pools A / B: kind, matrix, position (3 f32) */
static void put_mat_pool(uint32_t *p, const pool_t *P, uint32_t half, uint32_t mat, const blend_t *k)
{
    uint32_t cur = cur_of(P->a, P->b, half), prev = prev_of(P->a, P->b, half), j;
    double M[9];
    int i;
    for (j = 0; j < P->n; j++, cur += P->size, prev += P->size) {
        int16_t kind = n2_i16(cur);
        if (kind < 0)
            continue;
        w16(p, (int)j);
        w16(p, kind);
        if (kind == n2_i16(prev)) {
            rot_blend(prev + mat, cur + mat, k->w, M);
            put_rot(p, M);
            for (i = 0; i < 3; i++)
                wf(p, mix(k, prev, cur, 0x10 + 4u * (uint32_t)i));
        } else {
            rot_get(cur + mat, M);
            put_rot(p, M);
            for (i = 0; i < 3; i++)
                wraw(p, cur + 0x10 + 4u * (uint32_t)i);
        }
    }
}

static void put_pool_c(uint32_t *p, uint32_t half, const blend_t *k)
{
    const pool_t *P = &POOL_C;
    uint32_t cur = cur_of(P->a, P->b, half), prev = prev_of(P->a, P->b, half), j;
    int i;
    for (j = 0; j < P->n; j++, cur += P->size, prev += P->size) {
        int16_t kind = n2_i16(cur);
        if (kind < 0)
            continue;
        w16(p, (int)j);
        w16(p, kind);
        if (kind == n2_i16(prev))
            wtol(p, mix(k, prev, cur, 4) * 1024.0);
        else
            wtol(p, n2_f32(cur + 4) * 1024.0);
        wtol(p, n2_f32(cur + 8));
        for (i = 0; i < 3; i++)
            wraw(p, cur + 0xc + 4u * (uint32_t)i);
    }
}

static void put_pool_d(uint32_t *p, uint32_t half, const blend_t *k)
{
    const pool_t *P = &POOL_D;
    uint32_t cur = cur_of(P->a, P->b, half), prev = prev_of(P->a, P->b, half), j;
    int i;
    for (j = 0; j < P->n; j++, cur += P->size, prev += P->size) {
        int16_t kind = n2_i16(cur);
        if (kind < 0)
            continue;
        w16(p, (int)j);
        w16(p, n2_i16(cur + 2));
        for (i = 0; i < 4; i++) {
            uint32_t o = 4 + 4u * (uint32_t)i;
            if (kind == n2_i16(prev))
                wf(p, mix(k, prev, cur, o));
            else
                wraw(p, cur + o);
        }
    }
}

static void put_pool_e(uint32_t *p, uint32_t half, const blend_t *k)
{
    const pool_t *P = &POOL_E;
    uint32_t cur = cur_of(P->a, P->b, half), prev = prev_of(P->a, P->b, half), j;
    double M[9];
    for (j = 0; j < P->n; j++, cur += P->size, prev += P->size) {
        int16_t kind = n2_i16(cur);
        if (kind < 0)
            continue;
        w16(p, (int)j);
        w16(p, n2_i16(cur + 2));
        if (kind == n2_i16(prev)) {
            rot_blend(prev + 8, cur + 8, k->w, M);
            put_rot(p, M);
            wf(p, mix(k, prev, cur, 4));
        } else {
            rot_get(cur + 8, M);
            put_rot(p, M);
            wraw(p, cur + 4);
        }
    }
}

static void put_sparks(uint32_t *p, uint32_t half, const blend_t *k)
{
    const pool_t *P = &POOL_F;
    uint32_t cur = cur_of(P->a, P->b, half), prev = prev_of(P->a, P->b, half), j;
    int i;
    for (j = 0; j < P->n; j++, cur += P->size, prev += P->size) {
        int16_t kind = n2_i16(cur);
        if (kind == 0)
            continue;
        w16(p, (int)j);
        w16(p, kind);
        wraw(p, cur + 0x30);
        if (kind == n2_i16(prev)) {
            wf(p, mix(k, prev, cur, 0x2c));
            wraw(p, cur + 0x28);
            for (i = 0; i < 6; i++)
                wf(p, mix(k, prev, cur, 4 + 4u * (uint32_t)i));
        } else {
            wraw(p, cur + 0x2c);
            wraw(p, cur + 0x28);
            for (i = 0; i < 6; i++)
                wraw(p, cur + 4 + 4u * (uint32_t)i);
        }
    }
}

static void put_camera(uint32_t *p, uint32_t half, const blend_t *k)
{
    uint32_t cur = cur_of(CAM_A, CAM_B, half), prev = prev_of(CAM_A, CAM_B, half);
    double M[9];
    int i;
    w16(p, n2_i16(cur));
    w16(p, 0);
    rot_blend(prev + 0x10, cur + 0x10, k->w, M);
    put_rot(p, M);
    for (i = 0; i < 3; i++)
        wf(p, mix(k, prev, cur, 4 + 4u * (uint32_t)i));
}

/* a part's buffer goes to its file once it holds `limit` bytes or more */
static uint32_t flush(uint32_t file, uint32_t base, uint32_t ptr, uint32_t limit)
{
    uint32_t fp = n2_u32(file), b, size, a[4];
    if (!fp)
        return 0;
    b = n2_u32(base);
    size = n2_u32(ptr) - b;
    if (size < limit)
        return 0;
    a[0] = b; a[1] = 1; a[2] = size; a[3] = fp;
    n2_fx(FN_FWRITE, 4, a);
    n2_put_u32(ptr, n2_u32(base));
    return size;
}

N2_API void __cdecl n2_record_frame(void)
{
    uint32_t half, frames, mode, cars, prev, p, i;
    int32_t count;
    double t_prev, t_now, ahead, back;

    if (!n2_u32(REC_FILE))
        return;
    half = n2_u32(REC_HALF);
    frames = n2_u32(REC_FRAMES);
    count = n2_i32(CAR_COUNT);
    cars = cur_of(CARS_A, CARS_B, half);
    prev = prev_of(CARS_A, CARS_B, half);
    for (i = 0; (int32_t)i < count; i++) {
        snap_car(CARS + CAR_SIZE * i, cars + CAR_REC * i);
        if (frames == 0)
            n2_copy(prev + CAR_REC * i, cars + CAR_REC * i, CAR_REC);
    }

    mode = n2_u32(REC_MODE);
    if (mode == 2 && n2_u32(REC_LAP_SIZE) > REC_LAP_MAX)
        return;
    t_prev = n2_f64(REC_CLOCK);
    t_now = n2_f32(G_DT) + t_prev;
    n2_put_f64(REC_CLOCK, t_now);

    if (mode == 0) {
        uint32_t cam = cur_of(CAM_A, CAM_B, half);
        snap_pool(&POOL_A, half, frames);
        snap_pool(&POOL_B, half, frames);
        snap_pool(&POOL_C, half, frames);
        snap_pool(&POOL_D, half, frames);
        snap_pool(&POOL_E, half, frames);
        snap_pool(&POOL_F, half, frames);
        n2_copy(cam + 4, CAM_POS, 12);
        n2_copy(cam + 0x10, CAM_ROT, 36);
        n2_put_u32(cam, n2_u32(G_AID));
        if (frames == 0)
            n2_copy(prev_of(CAM_A, CAM_B, half), cam, CAM_REC);
    }

    /* ahead: how far the new clock is past the next tick; back: that tick minus
       the previous clock (both 0 before the first frame) */
    if (frames) {
        double tick = (double)frames / 15.0;
        ahead = t_now - tick;
        back = tick - t_prev;
    } else
        ahead = back = 0.0;

    while (ahead >= 0.0) {
        uint32_t start;
        blend_t k;
        p = n2_u32(REC_PTR);
        if (!p)
            p = n2_u32(REC_BASE);
        start = p;
        w32(&p, frames);
        w16(&p, n2_u16(REC_LAST_SIZE));
        w16(&p, 0);
        if (frames) {
            k.w = F(back / (n2_f64(REC_CLOCK) - t_prev));
            k.u = F(1.0 - k.w);
        } else {
            k.u = 0.0;
            k.w = 1.0;
        }
        for (i = 0; (int32_t)i < n2_i32(CAR_COUNT); i++)
            put_car(&p, prev_of(CARS_A, CARS_B, half) + CAR_REC * i, cur_of(CARS_A, CARS_B, half) + CAR_REC * i, &k);
        if (mode == 0) {
            n2_put_u8(p++, n2_u8(0x4c42a4u));
            n2_put_u8(p++, n2_u8(0x4c42a8u));
            n2_put_u8(p++, n2_u8(0x49930cu));
            n2_put_u8(p++, n2_u8(0x49ca8cu));
            n2_put_u8(p++, n2_u8(0x4a3a80u));
            n2_put_u8(p++, n2_u8(0x4a3a78u));
            n2_put_u8(p++, 1);
            n2_put_u8(p++, 0);
            put_mat_pool(&p, &POOL_A, half, 0x30, &k);
            put_mat_pool(&p, &POOL_B, half, 0x2c, &k);
            put_pool_c(&p, half, &k);
            put_pool_d(&p, half, &k);
            put_pool_e(&p, half, &k);
            put_sparks(&p, half, &k);
            put_camera(&p, half, &k);
        } else {
            for (i = 0; i < 8; i++)
                n2_put_u8(p++, 0);
        }
        n2_put_u32(REC_PTR, p);
        n2_put_u32(REC_LAST_SIZE, p - start);
        n2_put_i16(start + 6, (int16_t)(p - start));
        frames = n2_u32(REC_FRAMES) + 1;
        n2_put_u32(REC_FRAMES, frames);
        if (frames == 1)
            break;
        ahead = ahead - TICK;
        back = back + TICK;
    }

    p = n2_u32(REC_PTR);
    if (p) {
        uint32_t base = n2_u32(REC_BASE), size = p - base;
        if (n2_u32(REC_MODE) == 2)
            n2_put_u32(REC_LAP_SIZE, size);
        else if (size >= 0x8000u) {
            uint32_t a[4];
            a[0] = base; a[1] = 1; a[2] = size; a[3] = n2_u32(REC_FILE);
            n2_fx(FN_FWRITE, 4, a);
            n2_put_u32(REC_PTR, 0);
            n2_put_u32(REC_WRITTEN, n2_u32(REC_WRITTEN) + size);
        }
    }
    flush(SKID_FILE, SKID_BASE, SKID_PTR, 0x2000u);
    flush(CLOUD_FILE, CLOUD_BASE, CLOUD_PTR, 0x2000u);
    flush(TATS_FILE, TATS_BASE, TATS_PTR, 0x2000u);
    n2_put_u32(SND_WRITTEN, n2_u32(SND_WRITTEN) + flush(SND_FILE, SND_BASE, SND_PTR, 0x2000u));
    n2_put_u32(REC_HALF, half ^ 1u);
}

/* time of an event: the middle of the running frame */
static double event_time(void)
{
    return n2_f64(REC_CLOCK) - n2_f32(G_DT) * -0.5;
}

static uint32_t fbits(float v) { uint32_t u; memcpy(&u, &v, 4); return u; }

N2_API void __cdecl n2_record_sound(int sid, float x, float y, float z, float vol, float pitch)
{
    uint32_t p;
    if (!n2_u32(REC_FILE) || !n2_u32(SND_FILE))
        return;
    p = n2_u32(SND_PTR);
    n2_put_u32(SND_COUNT, n2_u32(SND_COUNT) + 1);
    wf(&p, event_time());
    w16(&p, 0);
    w16(&p, sid);
    wtol(&p, vol);
    wtol(&p, pitch * 4096.0);
    w32(&p, fbits(x));
    w32(&p, fbits(y));
    w32(&p, fbits(z));
    n2_put_u32(SND_PTR, p);
}

N2_API void __cdecl n2_record_channel(int sid, int ch, int owner)
{
    uint32_t p;
    if (!n2_u32(REC_FILE) || !n2_u32(SND_FILE))
        return;
    p = n2_u32(SND_PTR);
    n2_put_u32(SND_COUNT, n2_u32(SND_COUNT) + 1);
    wf(&p, event_time());
    w16(&p, 1);
    w16(&p, sid);
    w16(&p, ch);
    w16(&p, owner);
    n2_put_u32(SND_PTR, p);
}
