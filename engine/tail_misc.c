/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - small routines of the race frame's tail; C port of
 * tools/tail_412a70.py (see there for the memory layout and the setting).
 */
#include <math.h>
#include "tail_misc.h"

#define G_PRECIP        0x485724u   /* 0 none, 1 rain, 2 snow */
#define G_CAM_MAT       0x485784u
#define G_BOX_MAT       0x4a3a50u
#define G_PRECIP_COUNT  0x499308u
#define PRECIP          0x49fc50u
#define PRECIP_SIZE     0x18u
#define PRECIP_N        256
#define G_CAM_CAR       0x4af498u
#define G_DT            0x4d404cu
#define CARS            0x4ab8d8u
#define CAR_SIZE        0x778u

static int irem(int a, int b) { return a % b; }   /* C99 remainder = idiv */

static void precip_seed(void)
{
    int rain = n2_u32(G_PRECIP) == 1;
    int i;
    for (i = 0; i < PRECIP_N; i++) {
        uint32_t p = PRECIP + PRECIP_SIZE * (uint32_t)i;
        double x = F(F((double)irem(n2_rand(), 180)) - 90.0);
        double y = F(F((double)(n2_rand() & 0xff)) - 127.0);
        double z = F(F((double)(n2_rand() & 0xff)) - 10.0);
        double v;
        n2_put_f32(p, x);
        n2_put_f32(p + 4, y);
        n2_put_f32(p + 8, z);
        if (rain) {
            v = F(F((double)(n2_rand() & 0x10)) * 0.2);
            v = F(v - -35.0);
        } else {
            v = F(F((double)(n2_rand() & 0x3f)) * 0.2);
            v = F(v - -5.0);
        }
        n2_put_u32(p + 0xc, 0);
        n2_put_u32(p + 0x14, 0);
        n2_put_f32(p + 0x10, -v * 10.0);
    }
    n2_put_u32(G_PRECIP_COUNT, 0x100);
}

N2_API void __cdecl n2_precip_frame(void)
{
    double s, c, ln, b[9], X, Y, Z, w0, w1, w2, dt;
    uint32_t car;
    int i, k;
    if (n2_u32(G_PRECIP) == 0)
        return;
    s = n2_f32(G_CAM_MAT + 8);
    c = n2_f32(G_CAM_MAT + 0x20);
    ln = F(sqrt(s * s + c * c));
    if (ln > 0.0) {
        s = F(s / ln);
        c = F(c / ln);
        n2_put_f32(G_BOX_MAT + 0x00, c);
        n2_put_u32(G_BOX_MAT + 0x04, 0);
        n2_put_f32(G_BOX_MAT + 0x08, s);
        n2_put_u32(G_BOX_MAT + 0x0c, 0);
        n2_put_f32(G_BOX_MAT + 0x10, 1.0);
        n2_put_u32(G_BOX_MAT + 0x14, 0);
        n2_put_f32(G_BOX_MAT + 0x18, -s);
        n2_put_u32(G_BOX_MAT + 0x1c, 0);
        n2_put_f32(G_BOX_MAT + 0x20, c);
    } else
        n2_copy(G_BOX_MAT, G_CAM_MAT, 36);
    if (n2_u32(G_PRECIP_COUNT) == 0)
        precip_seed();
    car = CARS + CAR_SIZE * (uint32_t)n2_i32(G_CAM_CAR);
    X = F(-n2_f32(car + 0x114) * 10.0);
    Y = F(-n2_f32(car + 0x118) * 10.0);
    Z = F(-n2_f32(car + 0x11c) * 10.0);
    for (k = 0; k < 9; k++)
        b[k] = n2_f32(G_BOX_MAT + 4u * (uint32_t)k);
    w0 = F((X * b[0] + Y * b[3]) + Z * b[6]);
    w1 = F((X * b[1] + Y * b[4]) + Z * b[7]);
    w2 = F((X * b[2] + Y * b[5]) + Z * b[8]);
    dt = n2_f32(G_DT);
    for (i = 0; i < PRECIP_N; i++) {
        uint32_t p = PRECIP + PRECIP_SIZE * (uint32_t)i;
        double x = F(n2_f32(p) + (n2_f32(p + 0xc) + w0) * dt);
        double y = F(n2_f32(p + 4) + (w1 + n2_f32(p + 0x10)) * dt);
        double z = F(n2_f32(p + 8) + (n2_f32(p + 0x14) + w2) * dt);
        while (x < -90.0)
            x = F(x - -180.0);
        while (x > 90.0)
            x = F(x - 180.0);
        while (z < -10.0)
            z = F(z - -245.0);
        while (z > 255.0)
            z = F(z - 245.0);
        while (y < -20.0) {
            int r;
            x = F(F((double)irem(n2_rand(), 180)) - 90.0);
            r = n2_rand();
            y = F(y - -128.0);
            z = F(F((double)(r & 0xff)) - 10.0);
        }
        n2_put_f32(p, x);
        n2_put_f32(p + 4, y);
        n2_put_f32(p + 8, z);
    }
}
