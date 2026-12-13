/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - sine, cosine and arc tangent that give the same bits on every processor. The C library
 * chooses its way of computing by the processor, about 1 % of its results differ in the last bit; races
 * between computers need the same result everywhere. Only + - * / and floor on doubles, so the same
 * formulas in Python (tools/nativemath.py) give the same bits, too. Within about one last place. */
#include <math.h>
#include "n2mem.h"

static double small_sin(double r)                        /* |r| <= pi / 4: power series */
{
    static const double s[8] = {-0x1.5555555555555p-3, 0x1.1111111111111p-7, -0x1.a01a01a01a01ap-13, 0x1.71de3a556c734p-19,
                                -0x1.ae64567f544e4p-26, 0x1.6124613a86d09p-33, -0x1.ae7f3e733b81fp-41, 0x1.952c77030ad4ap-49};
    double z = r * r, p = s[7];
    int k;
    for (k = 6; k >= 0; k--)
        p = p * z + s[k];
    return r + r * z * p;
}

static double small_cos(double r)
{
    static const double c[8] = {0x1.5555555555555p-5, -0x1.6c16c16c16c17p-10, 0x1.a01a01a01a01ap-16, -0x1.27e4fb7789f5cp-22,
                                0x1.1eed8eff8d898p-29, -0x1.93974a8c07c9dp-37, 0x1.ae7f3e733b81fp-45, -0x1.6827863b97d97p-53};
    double z = r * r, p = c[7], h = 0.5 * z, w = 1.0 - h;
    int k;
    for (k = 6; k >= 0; k--)
        p = p * z + c[k];
    return w + (((1.0 - w) - h) + z * z * p);
}

static double turn(double x, int quarter)                /* sin(x + quarter * pi / 2) */
{
    double n, r;
    if (!(x > -1e15 && x < 1e15))
        return x - x;                                    /* no number */
    n = floor(x * 0x1.45f306dc9c883p-1 + 0.5);           /* 2 / pi */
    r = ((x - n * 0x1.921fb54400000p+0) - n * 0x1.0b4611a600000p-34) - n * 0x1.3198a2e037073p-69;
    quarter += (int)(n - 4.0 * floor(n * 0.25));
    x = quarter & 1 ? small_cos(r) : small_sin(r);
    return quarter & 2 ? -x : x;
}

double n2_sin(double x) { return turn(x, 0); }
double n2_cos(double x) { return turn(x, 1); }

double n2_atan2(double y, double x)
{
    static const double at[9] = {0x0.0p+0, 0x1.fd5ba9aac2f6ep-4, 0x1.f5b75f92c80ddp-3,     /* atan(k / 8) */
                                 0x1.6f61941e4def1p-2, 0x1.dac670561bb4fp-2, 0x1.1e00babdefeb4p-1,
                                 0x1.4978fa3269ee1p-1, 0x1.700a7c5784634p-1, 0x1.921fb54442d18p-1};
    static const double t[7] = {-0x1.5555555555555p-2, 0x1.999999999999ap-3, -0x1.2492492492492p-3, 0x1.c71c71c71c71cp-4,
                                -0x1.745d1745d1746p-4, 0x1.3b13b13b13b14p-4, -0x1.1111111111111p-4};
    double a = fabs(x), b = fabs(y), q, k, u, z, p;
    int i, steep = b > a;
    if (x != x || y != y)
        return x + y;
    q = steep ? a / b : a > 0.0 ? b / a : 0.0;
    if (q != q)
        q = 1.0;                                         /* both without end */
    k = floor(q * 8.0 + 0.5);
    u = (q - k * 0.125) / (1.0 + q * k * 0.125), z = u * u, p = t[6];
    for (i = 5; i >= 0; i--)
        p = p * z + t[i];
    q = at[(int)k] + (u + u * z * p);
    if (steep)
        q = 0x1.921fb54442d18p+0 - q;                     /* pi / 2 */
    if (signbit(x))
        q = 0x1.921fb54442d18p+1 - q;                     /* pi */
    return signbit(y) ? -q : q;
}
