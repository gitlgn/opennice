/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - the in-race camera in C (race loop 0x421164..0x421982, see camera.h).
 *
 * Camera state written here (the race frame's camera):
 *   f32 0x485770      projection scale: screen width 0x4e1a94 (view 2) or width / 10
 *   f32 0x485774      near distance: 0.5 (view 2) or 5.0
 *   f32 0x485778..80  position
 *   f32 0x485784..a4  rotation (row-major 3 x 3, columns right / up / forward)
 *   f32 0x485698..c4  rear-view mirror camera: position, rotation (option 0x10)
 * Per car record (0x4ab8d8 + 0x778 * car):
 *   f32 +0x78 / +0x7c chase distance / height (view 1, mouse look)
 *   f32 +0x80 / +0x84 up / forward offset of view 2
 *   f32 +0x88 / +0x8c up / forward offset of view 0
 *   f32 +0x408..0x410 chase camera point (x, y, z), follows the car
 *   i16 +0x5c         car type: mouse-look changes also go to the per-type table
 *                     0x4cbfe4 + 0x200 * type (+0 / +4 view 1, +8 / +0xc view 2,
 *                     +0x10 / +0x14 view 0)
 *   car body (record + 0xa8): +0 flags (0x20000: chase distance and height
 *   doubled), +4..+0xc position, +0x44 road point, +0x48 rotation, +0x78 / +0x80
 *   (view 2 tilts by 0.05 x these), +0xa4 (view 1 looks ahead by 0.1 x this along
 *   the forward axis).
 * Mouse (0x4492c0): i16 0x4d4adc / 0x4d4ad8 this frame's x / y movement, i16
 * 0x4d4f58 / 0x4d4f54 cursor, u16 0x4d4f5c buttons, u16 0x4d82b4 changed buttons.
 *
 * Floating point as the rest of the port: floats read as double, double
 * arithmetic in the original's order, F() where the original stores a float;
 * plain copies are copied as raw dwords.
 */
#include <math.h>
#include "camera.h"
#include "items_proj.h"          /* n2_orthonormalize 0x4145e0 */

#define CARS          0x4ab8d8u
#define CAR_SIZE      0x778u
#define G_CAM_CAR     0x4af498u
#define G_VIEW        0x4990c0u
#define G_OPTIONS     0x4d3e3cu
#define G_WIDTH       0x4e1a94u
#define G_HEIGHT      0x4e1ca4u
#define G_ROAD        0x4b2fb0u
#define ROAD_SIZE     0x68u
#define G_OFS_ON      0x4d82c0u    /* view offset on (option 0x2000000 off) */
#define G_OFS_X       0x4d5184u
#define G_OFS_Y       0x4d5188u
#define TYPE_TABLE    0x4cbfe4u

#define CAM_SCALE     0x485770u
#define CAM_NEAR      0x485774u
#define CAM_POS       0x485778u
#define CAM_ROT       0x485784u
#define MIR_POS       0x485698u
#define MIR_ROT       0x4856a4u

#define M_DX          0x4d4adcu
#define M_DY          0x4d4ad8u
#define M_CX          0x4d4f58u
#define M_CY          0x4d4f54u
#define M_BTN         0x4d4f5cu
#define M_BTN_CHG     0x4d82b4u

#define ONE           0x3f800000u
#define HALF          0x3f000000u
#define FIVE          0x40a00000u

/* locals of the race function by esp offset */
#define LU(o)       (L->s[(o) / 4])
#define LF(o)       ((double)lf_bits(L->s[(o) / 4]))
#define LSET(o, v)  (L->s[(o) / 4] = f_bits(v))

static float lf_bits(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static uint32_t f_bits(double v) { float f = (float)v; uint32_t u; memcpy(&u, &f, 4); return u; }

static int option(uint32_t bit) { return (n2_u32(G_OPTIONS) & bit) != 0; }

/* ------------------------------------------------------------------ mouse */

#ifdef N2_TEST
#define MOUSE_BUF(b) 0x7effd000u            /* scratch page of the test build */
#define MOUSE_RD(b, o, p, n) n2_rd(0x7effd000u + (o), (p), (n))
#else
#define MOUSE_BUF(b) ((uint32_t)(uintptr_t)(b))
#define MOUSE_RD(b, o, p, n) memcpy((p), (b) + (o), (n))
#endif

N2_API void __cdecl n2_mouse_poll(void)
{
    uint8_t buf[16], btn[4];
    uint32_t a[2], hr, bits = 0;
    int32_t lx, ly;
    int16_t cx, cy;
    int k;

    memset(buf, 0, sizeof buf);
    a[0] = 16;
    a[1] = MOUSE_BUF(buf);
    hr = n2_fx(N2_FX_MOUSE_STATE, 2, a);
    if (hr == 0x8007001eu) {               /* input lost: acquire again, no update */
        n2_fx(N2_FX_MOUSE_ACQUIRE, 0, NULL);
        return;
    }
    MOUSE_RD(buf, 0, &lx, 4);
    MOUSE_RD(buf, 4, &ly, 4);
    MOUSE_RD(buf, 12, btn, 4);
    cx = (int16_t)(n2_u16(M_CX) + (uint16_t)lx);
    cy = (int16_t)(n2_u16(M_CY) + (uint16_t)ly);
    n2_put_i16(M_DY, (int16_t)ly);
    n2_put_i16(M_DX, (int16_t)lx);
    n2_put_i16(M_CX, cx);
    n2_put_i16(M_CY, cy);
    if (!((int32_t)cx < n2_i32(G_WIDTH))) {
        cx = (int16_t)(n2_i32(G_WIDTH) - 1);
        n2_put_i16(M_CX, cx);
    }
    if (!((int32_t)cy < n2_i32(G_HEIGHT))) {
        cy = (int16_t)(n2_i32(G_HEIGHT) - 1);
        n2_put_i16(M_CY, cy);
    }
    if (cx < 0)
        n2_put_i16(M_CX, 0);
    if (cy < 0)
        n2_put_i16(M_CY, 0);
    for (k = 3; k >= 0; k--) {
        bits <<= 1;
        if (btn[k] & 0x80)
            bits |= 1;
    }
    n2_put_i16(M_BTN_CHG, (int16_t)(uint16_t)(bits ^ n2_u32(M_BTN)));
    n2_put_i16(M_BTN, (int16_t)bits);
}

/* ---------------------------------------------------------------- helpers */

static void rot_get(uint32_t a, double M[9])
{
    int i;
    for (i = 0; i < 9; i++)
        M[i] = n2_f32(a + 4u * (uint32_t)i);
}

static void rot_put(uint32_t a, const double M[9])
{
    int i;
    for (i = 0; i < 9; i++)
        n2_put_f32(a + 4u * (uint32_t)i, M[i]);
}

/* mouse look: (a, b) += (da, db), also stored for the car type at table offset t */
static void look(uint32_t rec, uint32_t o, double da, double db, uint32_t t)
{
    uint32_t row = TYPE_TABLE + t + ((uint32_t)(int32_t)n2_i16(rec + 0x5c) << 9);
    n2_put_f32(rec + o, da + n2_f32(rec + o));
    n2_put_f32(rec + o + 4, db + n2_f32(rec + o + 4));
    n2_put_u32(row, n2_u32(rec + o));
    n2_put_u32(row + 4, n2_u32(rec + o + 4));
}

/* camera point: body position + up * L14 + forward * L1c (views 0 and 2) */
static void body_point(n2_cam_loc *L, uint32_t body)
{
    double u = LF(0x14), f = LF(0x1c);
    LSET(0x2c, (n2_f32(body + 0x4c) * u + n2_f32(body + 0x50) * f) + LF(0x2c));
    n2_put_u32(CAM_POS, LU(0x2c));
    LSET(0x34, (n2_f32(body + 0x5c) * f + n2_f32(body + 0x58) * u) + LF(0x34));
    n2_put_u32(CAM_POS + 4, LU(0x34));
    LSET(0x28, (n2_f32(body + 0x64) * u + n2_f32(body + 0x68) * f) + LF(0x28));
    n2_put_u32(CAM_POS + 8, LU(0x28));
}

/* view 1: chase camera */
static void view_chase(n2_cam_loc *L, uint32_t rec, uint32_t body)
{
    double k, q, M[9], h, d, t;
    uint32_t base, p, nx, pos_y = n2_u32(body + 8);

    k = F(n2_f32(body + 0xa4) * 0.1);
    LSET(0x14, k);
    LSET(0x2c, n2_f32(body + 0x50) * k + LF(0x2c));    /* look-ahead point */
    LSET(0x28, n2_f32(body + 0x68) * k + LF(0x28));

    /* pull the chase point towards the look-ahead point to the chase distance
     * (distance <= 0 or NaN: from the mirrored point, level matrix) */
    if (n2_f32(rec + 0x78) > 0.0) {
        LSET(0x20, n2_f32(rec + 0x408) - LF(0x2c));
        LSET(0x24, n2_f32(rec + 0x410) - LF(0x28));
    } else {
        LSET(0x20, -n2_f32(rec + 0x408) - LF(0x2c));
        LSET(0x24, -n2_f32(rec + 0x410) - LF(0x28));
    }
    LU(0x1c) = n2_u32(rec + 0x78);
    if (n2_u32(body) & 0x20000u)
        LSET(0x1c, LF(0x1c) + LF(0x1c));
    q = sqrt(LF(0x20) * LF(0x20) + LF(0x24) * LF(0x24));
    n2_put_u32(rec + 0x40c, pos_y);
    LSET(0x14, q / LF(0x1c));
    LSET(0x20, LF(0x20) / LF(0x14));
    LSET(0x24, LF(0x24) / LF(0x14));
    n2_put_f32(rec + 0x408, LF(0x20) + LF(0x2c));
    n2_put_f32(rec + 0x410, LF(0x24) + LF(0x28));
    d = LF(0x20) / 50.0;           /* the original divides before it stores */
    LSET(0x24, LF(0x24) / 50.0);
    LSET(0x20, d);

    if (n2_f32(rec + 0x78) > 0.0) {
        /* up axis: the road's up vector between this road point and the next */
        base = n2_u32(G_ROAD);
        p = base + ROAD_SIZE * n2_u32(body + 0x44);
        nx = p + ROAD_SIZE;
        LU(0x34) = n2_u32(p + 0x1c);
        LU(0x2c) = n2_u32(p + 0x10);
        LU(0x28) = n2_u32(p + 0x28);
        h = n2_f32(nx + 0x30) - n2_f32(p + 0x30);
        LSET(0x14, n2_f32(rec + 0x30) - n2_f32(p + 0x30));
        t = LF(0x14) / h;
        LSET(0x18, -LF(0x24));
        LSET(0x14, t);
        M[0] = LF(0x18);
        M[1] = F((n2_f32(nx + 0x10) - LF(0x2c)) * LF(0x14) + LF(0x2c));
        M[2] = F(-LF(0x20));
        M[3] = 0.0;
        M[4] = F((n2_f32(nx + 0x1c) - LF(0x34)) * LF(0x14) + LF(0x34));
        M[5] = 0.0;
        M[6] = LF(0x20);
        M[7] = F((n2_f32(nx + 0x28) - LF(0x28)) * LF(0x14) + LF(0x28));
        M[8] = LF(0x18);
    } else {
        LSET(0x18, -LF(0x24));
        M[0] = LF(0x18);
        M[1] = 0.0;
        M[2] = F(-LF(0x20));
        M[3] = 0.0;
        M[4] = 1.0;
        M[5] = 0.0;
        M[6] = LF(0x20);
        M[7] = 0.0;
        M[8] = LF(0x18);
    }
    n2_orthonormalize(M);
    rot_put(CAM_ROT, M);

    /* camera = chase point + up * (height - up.y * distance) */
    LSET(0x14, n2_f32(rec + 0x7c) - M[5] * n2_f32(rec + 0x78));
    if (n2_u32(body) & 0x20000u)
        LSET(0x14, LF(0x14) + LF(0x14));
    n2_put_f32(CAM_POS, LF(0x14) * M[1] + n2_f32(rec + 0x408));
    n2_put_f32(CAM_POS + 4, LF(0x14) * M[4] + n2_f32(rec + 0x40c));
    n2_put_u32(CAM_NEAR, FIVE);
    n2_put_f32(CAM_POS + 8, LF(0x14) * M[7] + n2_f32(rec + 0x410));
    LSET(0x18, (double)n2_i32(G_WIDTH));
    n2_put_f32(CAM_SCALE, LF(0x18) / 10.0);
}

N2_API void __cdecl n2_camera_frame(n2_cam_loc *L)
{
    uint32_t rec = CARS + CAR_SIZE * n2_u32(G_CAM_CAR), body = rec + 0xa8, view;
    double A[9], B[9], C[9];
    int i;

    LU(0x2c) = n2_u32(body + 4);
    LU(0x34) = n2_u32(body + 8);
    LU(0x28) = n2_u32(body + 0xc);
    n2_mouse_poll();
    LSET(0x18, (double)n2_i16(M_DY));
    LSET(0x18, -LF(0x18) * 0.025);
    LSET(0x38, (double)n2_i16(M_DX));
    LSET(0x38, LF(0x38) * 0.025);

    view = n2_u32(G_VIEW);
    if (view == 2) {
        if (LU(0x5c)) {
            look(rec, 0x80, LF(0x18), LF(0x38), 8);
            LU(0x18) = n2_u32(rec + 0x80);
        }
        LU(0x14) = n2_u32(rec + 0x80);
        LU(0x1c) = n2_u32(rec + 0x84);
        body_point(L, body);
        LSET(0x18, n2_f32(body + 0x78) * 0.05);
        n2_rot_euler(LF(0x18), 0.0, F(n2_f32(body + 0x80) * 0.05), B);
        for (i = 0; i < 9; i++)
            LSET(0x68 + 4 * i, B[i]);
        rot_get(body + 0x48, A);
        n2_mat_mul(A, B, C);
        rot_put(CAM_ROT, C);
        n2_put_u32(CAM_NEAR, HALF);
        n2_put_f32(CAM_SCALE, (double)n2_i32(G_WIDTH));
    } else if (view == 1) {
        if (LU(0x5c)) {
            look(rec, 0x78, LF(0x38), LF(0x18), 0);
            LU(0x38) = n2_u32(rec + 0x78);
        }
        view_chase(L, rec, body);
    } else if (view == 0) {
        if (LU(0x5c)) {
            look(rec, 0x88, LF(0x18), LF(0x38), 0x10);
            LU(0x18) = n2_u32(rec + 0x88);
        }
        LU(0x14) = n2_u32(rec + 0x88);
        LSET(0x18, (double)n2_i32(G_WIDTH));
        LU(0x1c) = n2_u32(rec + 0x8c);
        body_point(L, body);
        n2_copy(CAM_ROT, body + 0x48, 36);
        n2_put_f32(CAM_SCALE, LF(0x18) / 10.0);
        n2_put_u32(CAM_NEAR, FIVE);
    }

    /* view offset (mouse / keys look around, 0x4d82c0) */
    if (n2_u32(G_OFS_ON) && !option(0x2000000u)) {
        LU(0x2c) = n2_u32(G_OFS_X);
        LU(0x34) = n2_u32(G_OFS_Y);
        LSET(0x18, LF(0x2c) * 1.8);
        {
            double b = LF(0x18);
            LSET(0x18, -LF(0x34) * 1.2);
            n2_rot_euler(LF(0x18), b, 0.0, B);
        }
        for (i = 0; i < 9; i++)
            LSET(0x68 + 4 * i, B[i]);
        rot_get(CAM_ROT, A);
        n2_mat_mul(A, B, C);
        for (i = 0; i < 9; i++)
            LSET(0xe4 + 4 * i, C[i]);
        rot_put(CAM_ROT, C);
    }

    /* rear-view mirror camera: 9.25 up along the car's up axis, looking back */
    if (option(0x10u)) {
        n2_put_f32(MIR_POS, n2_f32(body + 4) - n2_f32(body + 0x4c) * -9.25);
        n2_put_f32(MIR_POS + 4, n2_f32(body + 8) - n2_f32(body + 0x58) * -9.25);
        n2_put_f32(MIR_POS + 8, n2_f32(body + 0xc) - n2_f32(body + 0x64) * -9.25);
        for (i = 0; i < 3; i++) {
            n2_put_u32(MIR_ROT + 12u * (uint32_t)i, n2_u32(body + 0x48 + 12u * (uint32_t)i));
            n2_put_u32(MIR_ROT + 12u * (uint32_t)i + 4, n2_u32(body + 0x4c + 12u * (uint32_t)i));
        }
        n2_put_f32(MIR_ROT + 8, -n2_f32(body + 0x50));
        n2_put_f32(MIR_ROT + 20, -n2_f32(body + 0x5c));
        n2_put_f32(MIR_ROT + 32, -n2_f32(body + 0x68));
    }
}
