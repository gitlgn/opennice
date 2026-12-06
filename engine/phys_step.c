/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - physics step 0x431a80: section A (step_begin), the drivetrain
 * sub-steps, section C's frame (step_end) and the tyre section _ground
 * (C port of tools/physics.py, same names and order).
 */
#include <math.h>
#include "physics.h"

#define OPTIONS    0x4d3e3cu
#define PLAYER     0x4ab8c0u
#define G_SCALE    0x4c5afcu
#define G_NO_BUMPS 0x485724u

/* 0x4481a0 on the seed in memory */
int n2_rand(void)
{
    uint32_t s = n2_u32(SEED) * 0xcba9u;
    n2_put_u32(SEED, s);
    return ((int32_t)s >> 8) & 0x7fff;
}

/* x87 division: no exception on a zero divisor (0/0 = negative 'indefinite' NaN) */
double n2_div(double a, double b)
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

/* 0x45c030 _ftol: truncation, low dword; NaN / out of range -> 0 */
int32_t n2_ftol(double x)
{
    if (x != x || !(-9.2233720368547758e18 <= x && x < 9.2233720368547758e18))
        return 0;
    return (int32_t)(uint32_t)(uint64_t)(int64_t)x;
}

/* 0x414350 */
void n2_rot_euler(double a, double b, double c, double o[9])
{
    double sa = n2_sin(a), ca = n2_cos(a), sb = n2_sin(b), cb = n2_cos(b), sc = n2_sin(c), cc = n2_cos(c);
    o[0] = F(cb * cc - sa * (sb * sc));
    o[1] = F(cb * sc + cc * (sa * sb));
    o[2] = F(ca * sb);
    o[3] = F(-(ca * sc));
    o[4] = F(ca * cc);
    o[5] = F(-sa);
    o[6] = F(-(cc * sb) - cb * (sa * sc));
    o[7] = F(cb * (cc * sa) - sb * sc);
    o[8] = F(ca * cb);
}

/* 0x414220 */
void n2_mat_mul(const double A[9], const double B[9], double o[9])
{
    double r[9];
    r[0] = F((A[1] * B[3] + A[2] * B[6]) + A[0] * B[0]);
    r[1] = F((A[0] * B[1] + A[1] * B[4]) + A[2] * B[7]);
    r[2] = F((A[0] * B[2] + A[2] * B[8]) + A[1] * B[5]);
    r[3] = F((A[3] * B[0] + A[5] * B[6]) + A[4] * B[3]);
    r[4] = F((A[3] * B[1] + A[5] * B[7]) + A[4] * B[4]);
    r[5] = F((A[5] * B[8] + A[4] * B[5]) + A[3] * B[2]);
    r[6] = F((A[6] * B[0] + A[7] * B[3]) + A[8] * B[6]);
    r[7] = F((A[8] * B[7] + A[7] * B[4]) + A[6] * B[1]);
    r[8] = F((A[6] * B[2] + A[7] * B[5]) + A[8] * B[8]);
    memcpy(o, r, sizeof r);
}

static void rot_get(uint32_t car, double R[9])
{
    int i;
    for (i = 0; i < 9; i++)
        R[i] = D(ROT + i);
}

/* ------------------------------------------------------------ section A */
static float step_begin(uint32_t car, float dtf, double corners[4][3])
{
    double dt = (double)dtf, R[9];
    float k, t;
    int i;
    CPY(ROT_PREV, ROT, 9);
    CPY(POS_PREV, POS, 3);
    CPY(0x90, 0x8e, 1);
    k = (float)(D(DRAG_FACTOR) * D(DRAG));
    if (U(FLAGS) & 0x8000)
        k = k - (float)(D(DRAG) * -2.0);          /* float32 arithmetic (numpy) */
    if (U(FLAGS) & 0x10000)
        k = k - (float)(D(DRAG) * -2.0);
    t = (float)(D(0x149) - 0.5);
    if (t > 0.0f)
        k = (float)((1.0 - (double)t * -3.0) * (double)k);
    k = (float)((double)k * dt);
    for (i = 0; i < 3; i++)
        SET(VEL + i, D(VEL + i) - (double)k * D(VEL + i));
    rot_get(car, R);
    for (i = 0; i < 4; i++) {
        double x = D(HALF_TRACK), z = D(i < 2 ? Z_FRONT : Z_REAR), y = 0.0, w[3];
        unsigned bit = 0x40u << i;
        int j;
        if (!(i & 1))
            x = -x;
        w[0] = F(((R[0] * x + R[1] * y) + R[2] * z) + D(POS));
        w[1] = F(((R[3] * x + R[4] * y) + R[5] * z) + D(POS + 1));
        w[2] = F(((R[6] * x + R[7] * y) + R[8] * z) + D(POS + 2));
        for (j = 0; j < 3; j++)
            corners[i][j] = w[j];
        if (!(U(FLAGS) & bit)) {
            for (j = 0; j < 3; j++)
                SET(CORNER + 3 * i + j, w[j]);
            SETU(FLAGS, U(FLAGS) | bit);
        }
    }
    SET(0xa0, D(0xa0) - dt * D(0xa0) * (0.1 - D(0x8e) / -1000.0));
    return (float)(dt * 0.1);
}

/* ------------------------------------------------------------ sub-steps */
static double torque(uint32_t car, double x)
{
    int i = (int)x;
    double t0 = D(TORQUE + i);
    return t0 + (D(TORQUE + i + 1) - t0) * n2_fmod(x, 1.0);
}

static double clamp14(double x) { return x > 14.0 ? 14.0 : x; }

static int gear(uint32_t car) { return G16(2 * GEAR); }

static double wheel_rpm(uint32_t car, int gr, double sc)
{
    double w = F(D(WHEEL) / (D(WHEEL_RADIUS) * 0.1 * sc));
    return F(F(D(RATIO + gr) * w) * 60.0);
}

N2_API double __cdecl n2_substep(uint32_t car, float dtf, double acc, double *y_last)
{
    double dt = (double)dtf, sc = n2_f32(G_SCALE);
    double M2 = D(ROT + 2), M5 = D(ROT + 5), M8 = D(ROT + 8);
    uint32_t options = n2_u32(OPTIONS), player = n2_u32(PLAYER), fl;
    int drv_auto = n2_i16(0x4c5b88u + U(0) * DRIVER), drv_double = n2_i16(0x4c5c1au + U(0) * DRIVER);
    double t, rw, c = 0.0, thr, x, tq, p, y, z, w, k, zz, Fd, G, e6, h;
    int gr;

    if (S(0xae) < 0.0f || S(0x141) > 0.0f)
        SET(AUTO_RPM, 1.0);
    t = F((1200.0 - D(RPM)) / 2400.0);
    if (t > 1.0)
        t = 1.0;
    if (t < 0.0)
        t = 0.0;
    if (S(AUTO_RPM) < (float)t)
        SET(AUTO_RPM, t);

    rw = wheel_rpm(car, gear(car), sc);

    if (S(0x14d) < 0.9f && gear(car) > 0 && ((options & 0x100) || U(0) != player)) {
        if (S(SHIFT_TIMER) > 0.0f) {
            SET(SHIFT_TIMER, D(SHIFT_TIMER) - dt);
            if (S(SHIFT_TIMER) < 0.0f)
                SET(SHIFT_TIMER, 0.0);
        }
        if (S(SHIFT_TIMER) < 0.0f) {
            SET(SHIFT_TIMER, dt + D(SHIFT_TIMER));
            if (S(SHIFT_TIMER) > 0.0f)
                SET(SHIFT_TIMER, 0.0);
        }
        gr = gear(car);
        if (gr > 1 && S(SHIFT_TIMER) <= 0.0f) {
            double a, b;
            x = clamp14(F(wheel_rpm(car, gr - 1, sc) / 1000.0));
            a = F(D(RATIO + gr - 1) * F(torque(car, x)) * 0.9);
            x = clamp14(F(rw / 1000.0));
            b = F(D(RATIO + gr) * F(torque(car, x)));
            if (a > b) {
                SET(SHIFT_TIMER, -1.0);
                SETG16(2 * GEAR, G16(2 * GEAR) - 1);
                SET(CLUTCH, 0.0);
                SET(SHIFT_SLIP, 0.5);
            }
        }
        gr = gear(car);
        fl = U(FLAGS);
        if ((fl & 0xc) && !(fl & 0x400) && gr < G16(2 * GEAR_MAX + 1)
                && S(CLUTCH) == 1.0f && S(SHIFT_TIMER) >= 0.0f) {
            double a, b;
            x = clamp14(F(wheel_rpm(car, gr + 1, sc) / 1000.0));
            a = F(D(RATIO + gr + 1) * F(torque(car, x)));
            x = clamp14(F(rw / 1000.0));
            b = F(D(RATIO + gr) * F(torque(car, x)));
            if (a > b) {
                SET(SHIFT_TIMER, 1.0);
                SETG16(2 * GEAR, G16(2 * GEAR) + 1);
                SET(CLUTCH, 0.0);
                SET(SHIFT_SLIP, 0.5);
            }
        }
    }

    if ((U(FLAGS) & 0x40000) || gear(car) == 0) {
        SET(CLUTCH, 0.0);
    } else {
        if (S(RPM) < 700.0f) {
            c = 0.0;
            SET(CLUTCH, 0.0);
            SET(RPM, 700.0);
        } else {
            double e = D(RPM), r = gear(car) > 0 ? rw : F(-rw);
            if (e <= r) {
                c = 1.0;
            } else {
                double d;
                c = F((e - 1500.0) / 3500.0);
                if (c < 0.0)
                    c = 0.0;
                d = F((r - 700.0) / 3700.0);
                if (d > 0.0)
                    c = F(c + d);
                if (c > 1.0)
                    c = 1.0;
            }
        }
        if (S(CLUTCH) < (float)c) {
            SET(CLUTCH, D(CLUTCH) - dt * -6.0);
            if (S(CLUTCH) > (float)c)
                SET(CLUTCH, c);
        } else {
            SET(CLUTCH, D(CLUTCH) - dt * 6.0);
            if (S(CLUTCH) < (float)c)
                SET(CLUTCH, c);
        }
    }

    if (S(SHIFT_SLIP) == 0.5f && gear(car) != 0) {
        double e = F(wheel_rpm(car, gear(car), sc) / D(RPM_MAX));
        if (e < 0.0)
            e = F(e * -3.0);
        e = F(e - 1.0);
        if (e > 0.0)
            SET(0x14d, D(0x14d) - e * -0.03);
    }

    if (gear(car) > 1 && S(CLUTCH) < 0.6f && S(RPM) > 3000.0f) {
        if (S(SHIFT_SLIP) > 0.0f) {
            double q;
            SET(CLUTCH, 0.0);
            t = F(D(0x14d) - 0.5);
            if (t < 0.0)
                t = 0.0;
            q = F(1.0 - t * -8.0);
            SET(SHIFT_SLIP, D(SHIFT_SLIP) - dt * 4.0 / q);
        }
        thr = 0.0;
    } else {
        thr = D(AUTO_RPM);
        SET(SHIFT_SLIP, 0.0);
    }
    if (S(0x145) > 0.8f) {
        int n = (int)((D(0x145) - 0.8) * 100.0);
        int r = n2_rand();
        if (r % 25 < n)
            thr = F(thr * 0.2);
    }
    SET(THROTTLE, thr);

    x = clamp14(F(D(RPM) / 1000.0));
    tq = F(torque(car, x));
    if (S(0xae) < 0.0f || S(0x141) > 0.0f) {
        double a0 = D(0xa0) - dt * D(RPM) * -0.3 / D(RPM_MAX);
        tq = F(tq * 3.0);
        SET(0xa0, a0);
    }
    if (S(0x141) > 0.0f) {
        SET(0x141, D(0x141) - dt);
        if (S(0x141) < 0.0f)
            SET(0x141, 0.0);
    }
    if (S(0x143) > 0.0f) {
        SET(0x143, D(0x143) - dt);
        if (S(0x143) < 0.0f)
            SET(0x143, 0.0);
        thr = F(thr * 0.1);
    }
    if (S(0x144) > 0.0f) {
        SET(0x144, D(0x144) - dt);
        if (S(0x144) < 0.0f)
            SET(0x144, 0.0);
        tq = 0.0;
    }
    p = F(D(0x145) - 0.5);
    y = F(thr * tq);
    if (p > 0.0)
        y = F((1.0 - p) * y);
    z = (1.0 - thr) * D(RPM) / D(0x98);
    p = F(D(RPM) / D(RPM_MAX) - 1.0);
    y = F(y - z);
    if (p > 0.0)
        y = F(y - D(0x97) * p);
    *y_last = y;

    w = F((D(RPM) - rw) / D(0x98) / dt + y);
    SET(TORQUE_OUT, w);
    k = D(0x97) * D(CLUTCH);
    if (S(0xae) < 0.0f)
        k = k * 3.0;
    k = F(k);
    if (w < 0.0)
        k = -k;
    if (fabs(w) > fabs(k))
        w = k;
    zz = F(y - w);
    SET(RPM, zz * dt * D(0x98) + D(RPM));

    fl = U(FLAGS);
    gr = gear(car);
    Fd = F(F(D(RATIO + gr) * w) / (D(WHEEL_RADIUS) * 0.1));
    G = F(Fd / D(0x5c));
    if (!(fl & 0xc)) {
        SET(WHEEL, Fd * dt / (D(WHEEL_RADIUS) * 50.0) + D(WHEEL));
        return acc;
    }
    if (gr == 0) {
        fl &= ~0x400u;
        SETU(FLAGS, fl);
    }
    fl = U(FLAGS);
    if (fl & 0x400) {
        e6 = zz;
    } else {
        double lim;
        if (gr < 2 && !(fl & 0x800)) {
            SET(SPIN, D(SPIN) - dt);
            if (S(SPIN) < 0.0f)
                SET(SPIN, 0.0);
        } else {
            SET(SPIN, 0.5);
        }
        lim = F(D(0x6c) * D(0x96));
        if (drv_double == 1)
            lim = F(lim + lim);
        if (lim < fabs(Fd) && S(SPIN) == 0.0f)
            SETU(FLAGS, U(FLAGS) | 0x400);
        e6 = 0.0;
    }
    if (!(U(FLAGS) & 0x400)) {
        SET(0x6b, 0.0);
        SET(0x6e, 0.0);
        h = F(G * dt);
        SET(VEL, h * M2 + D(VEL));
        acc = F(acc - h / dt * 0.05);
        SET(VEL + 1, h * M5 + D(VEL + 1));
        SET(VEL + 2, h * M8 + D(VEL + 2));
        SET(WHEEL, D(VEL + 2) * M8 + D(VEL) * M2 + D(VEL + 1) * M5);
        return acc;
    }
    {
        double sv, kk, fr, d;
        SET(0x6b, 0.9);
        SET(0x6e, e6);
        SET(WHEEL, Fd * dt / (D(WHEEL_RADIUS) * 20.0) + D(WHEEL));
        sv = F(D(WHEEL) - (D(VEL + 2) * M8 + D(VEL) * M2 + D(VEL + 1) * M5));
        kk = (n2_u32(G_NO_BUMPS) == 0 && drv_auto != 0) ? -0.01 : -0.002;
        SET(0x146, D(0x146) - fabs(sv) * dt * D(0x6c) * kk);
        fr = F(D(0x96) * D(0x6c) / (1.0 - fabs(sv) * -0.05));
        if (sv < 0.0)
            fr = -fr;
        if (fabs(fr) > fabs(Fd) && D(0x96) * D(0x6c) / fabs(fr) < 1.5) {
            SETU(FLAGS, U(FLAGS) & ~0x400u);
            SET(SPIN, 0.5);
        } else {
            Fd = fr;
        }
        SET(WHEEL, D(WHEEL) - fr * dt / (D(WHEEL_RADIUS) * 20.0));
        d = F(Fd * dt / D(0x5c));
        SET(VEL, D(VEL) + d * M2);
        SET(VEL + 1, d * M5 + D(VEL + 1));
        acc = F(acc - d / dt * 0.25);
        SET(VEL + 2, d * M8 + D(VEL + 2));
    }
    return acc;
}

/* ------------------------------------------------------------ _ground */
#define R(i) D(ROT + (i))

static void ground(uint32_t car, n2_c *c, double dt)
{
    uint32_t ci = U(0), drv = 0x4c5b88u + ci * DRIVER, player = n2_u32(PLAYER), surf;
    double vx, vy, vz, n, k, py, pz, steer, bk, vf, acc, fx, fy, fz, vn, px, qy, qz, yaw;
    double cx, cy, cz, lat, T[9], rot[9], e[9], ex, ey, ez, nx, ny, nz, dx, dy, dz, dn, dyaw, dl;
    double k1, k2, gx, gy, gz, skid, side, roll, x0;
    int i;

    vx = D(VEL);
    n = F(R(1) * vx + R(4) * D(VEL + 1) + R(7) * D(VEL + 2));
    k = F(D(0x6d) * dt);
    py = F(D(VEL + 1) - n * R(4));
    pz = F(D(VEL + 2) - n * R(7));
    SET(VEL, D(VEL) - (vx - n * R(1)) * k);
    SET(VEL + 1, D(VEL + 1) - k * py);
    SET(VEL + 2, D(VEL + 2) - k * pz);

    if (!(U(FLAGS) & 3) && ci == player) {
        c->l6c = F(n2_f32(0x4d404c) + D(0x5e));
        SET(0x5e, c->l6c);
        if (S(0x5e) > 1.0f)
            SET(0x5e, 1.0);
    } else {
        SET(0x5e, 0.0);
    }
    if (S(0x144) == 0.0f)
        CPY(0x5f, 0x5d, 1);
    steer = D(0x5f);
    if (S(0x140) > 0.0f) {
        c->l6c = F(D(0x140) - dt);
        SET(0x140, c->l6c);
        if (S(0x140) < 0.0f)
            SET(0x140, 0.0);
        steer = F(-steer);
    }
    surf = U(FLAGS) & 0x18000;
    if (surf) {
        double m = F(n2_fmod(n2_f32(0x4d4048) * 6.0, n2_f32(0x4c5afc)));
        double w = F((n2_sin(m) + n2_cos(py + py)) * 0.01);
        if (surf == 0x8000)
            steer = F(steer - fabs(w));
        else if (surf == 0x10000)
            steer = F(fabs(w) + steer);
        else
            steer = F(steer + w);
    }

    if (steer != 0.0 && S(0x5e) <= 0.5f) {
        double rr = F(n2_cos(steer) * (D(Z_FRONT) - D(Z_REAR)) / n2_sin(steer)), zr, d;
        rr = F(rr * 0.1);
        zr = F(-D(Z_REAR) * 0.1);
        d = F(sqrt(rr * rr + zr * zr));
        if (rr < 0.0)
            d = F(-d);
        rr = F(rr / d);
        zr = F(zr / d);
        c->inv_r = F(1.0 / d);
        c->fwd[0] = F(rr * R(2) + zr * R(0));
        c->fwd[1] = F(zr * R(3) + rr * R(5));
        c->fwd[2] = F(zr * R(6) + rr * R(8));
    } else {
        c->inv_r = 0.0;
        c->fwd[0] = R(2);
        c->fwd[1] = R(5);
        c->fwd[2] = R(8);
    }
    fx = c->fwd[0]; fy = c->fwd[1]; fz = c->fwd[2];

    vx = D(VEL); vy = D(VEL + 1); vz = D(VEL + 2);
    if (!(U(FLAGS) & 0x20000)) {
        double p = F(D(0x147) - 0.5);
        bk = F(D(0x8b) * D(0x9a) * dt);
        if (p < 0.0)
            p = 0.0;
        if (p > 0.5)
            p = 0.5;
        bk = F((1.0 - p * 1.95) * bk);
    } else {
        bk = F(D(0x99) * 0.5);
    }
    if (S(0x144) > 0.0f)
        bk = F(D(0x99) * 0.5);
    if (S(0x142) > 0.0f) {
        c->l6c = F(D(0x142) - dt);
        SET(0x142, c->l6c);
        if (S(0x142) < 0.0f)
            SET(0x142, 0.0);
        bk = F(bk * 0.1);
    }
    vf = F(R(8) * D(VEL + 2) + R(2) * D(VEL) + R(5) * D(VEL + 1));
    if (vf < 0.0)
        bk = F(-bk);
    if (!(fabs(vf) > fabs(bk)))
        bk = vf;
    acc = F(c->acc - bk / dt * -0.05);
    vx = F(vx - bk * R(2));
    vy = F(vy - bk * R(5));
    vz = F(vz - bk * R(8));
    if (acc > 1.0)
        acc = 1.0;
    if (acc < -1.0)
        acc = -1.0;
    acc = F(acc * dt);
    c->acc = acc;
    SET(0x48, acc + D(0x48));
    SET(0x147, D(0x147) - bk * vf * -0.00015 / D(0x99));

    vn = F(fz * vz + fy * vy + fx * vx);
    px = F(fx * vn); qy = F(fy * vn); qz = F(fz * vn);
    yaw = F(c->inv_r * vn);
    cx = F(fz * R(4) - fy * R(7));
    cy = F(fx * R(7) - fz * R(1));
    cz = F(fy * R(1) - fx * R(4));
    lat = F(D(VEL) * cx + D(VEL + 1) * cy + D(VEL + 2) * cz);
    lat = F(D(0x6b) * lat);
    if (fabs(lat) > 0.01)
        yaw = F(F(-lat * 1.5) + yaw);

    for (i = 0; i < 9; i++)
        e[i] = R(i);
    n2_rot_euler(0.0, F(dt * yaw), 0.0, rot);
    n2_mat_mul(e, rot, T);
    ex = F(qz * R(6) + qy * R(3) + px * R(0));
    ey = F(qy * R(4) + px * R(1) + qz * R(7));
    ez = F(qy * R(5) + px * R(2) + qz * R(8));
    nx = F(T[2] * ez + T[1] * ey + T[0] * ex);
    ny = F(T[5] * ez + T[4] * ey + T[3] * ex);
    nz = F(T[8] * ez + T[7] * ey + T[6] * ex);
    n2_rot_euler(0.0, D(0x5f), 0.0, rot);
    n2_mat_mul(e, rot, c->wheel_rot);

    dx = F(nx - D(VEL));
    dz = F(nz - D(VEL + 2));
    dy = F(ny - D(VEL + 1));
    dn = F(R(1) * dx + R(7) * dz + R(4) * dy);
    dx = F(dx - R(1) * dn);
    dy = F(dy - R(4) * dn);
    dz = F(dz - R(7) * dn);
    dyaw = F(yaw - D(0x49));
    dl = F(sqrt(dx * dx + dy * dy + dz * dz));
    n2_put_f32(0x4ab82c, F(dl / dt));

    if (n2_i16(drv + 0x8a) == 1) {
        k1 = k2 = 1.0;
    } else {
        double slip, cl, gr;
        if (S(0x6b) >= 0.01f)
            slip = F((fabs(dyaw) * D(0x62) + dl) / dt - -160.0);
        else
            slip = F((fabs(dyaw) * D(0x62) + dl) / dt);
        if (dl > 0.0) {
            cl = F(dy / dl * R(3) + dz / dl * R(6) + dx / dl * R(0));
            cl = F(cl * cl);
        } else {
            cl = 1.0;
        }
        gr = F((1.0 - cl) * D(0x99) + D(0x61) * cl);
        gr = F(D(0x6c) * gr);
        if (ci != player && U(0x10c) != 0)
            gr = F(gr * 1.5);
        if (n2_i16(drv + 0x92) == 1)
            gr = F(gr + gr);
        gr = F((1.0 - (1.0 - 500.0 / (D(0x6a) - -500.0)) * -0.2) * gr);
        k1 = slip > 1.0 ? F(gr / slip) : 1.0;
        if (k1 > 1.0)
            k1 = 1.0;
        SET(0x6a, slip);
        k2 = S(0x6b) < 0.01f ? k1 : F(k1 * 0.5);
    }
    c->k = k1;
    gx = F(dx * k1); gy = F(dy * k1); gz = F(dz * k1);
    ex = F(dx - gx); ey = F(dy - gy); ez = F(dz - gz);
    SET(0x49, dyaw * k2 + D(0x49));
    SET(VEL, gx + D(VEL));
    SET(VEL + 1, gy + D(VEL + 1));
    SET(VEL + 2, gz + D(VEL + 2));
    skid = F(sqrt(ex * ex + ey * ey + ez * ez) / dt);
    if (n2_u32(G_NO_BUMPS) == 0 && n2_i16(drv) != 0)
        skid = F(skid * 5.0);
    SET(0x146, D(0x146) - skid * dt * D(0x6c) * -0.0007 / D(0x61));
    n2_put_f32(0x4ab820, F(sqrt(gx * gx + gy * gy + gz * gz) / dt));
    if (S(0x5e) < 0.2f) {
        double *W = c->wheel_rot;
        double q = F(W[8] * D(VEL + 2) + W[5] * D(VEL + 1) + W[2] * D(VEL));
        if (q < 0.0)
            q = F(-q);
        q = F(c->inv_r * q * 6.0);
        q = F(q / sqrt(D(0x61)));
        c->lbc = F(q * D(0x6c) * k1 * k1);
    }
    side = F(R(3) * gy + R(6) * gz + R(0) * gx);
    roll = c->l6c = F(side / n2_f32(0x4ab848) * -0.04);
    x0 = dt * side;
    SET(0x49, D(0x49) - x0 * (S(0xb0) < 0.0f ? -1.4 : 0.56));
    SET(0x4a, roll + D(0x4a));
    if (S(0x5e) < 0.2f)
        c->lbc = F(c->lbc - (1.0 - k1 * k1) * D(0x49) * D(0x6c) * 0.5);
}

/* ------------------------------------------------------------ section C */
N2_API void __cdecl n2_step_end(uint32_t car, const n2_ctx *ctx)
{
    n2_c cc, *c = &cc;
    double dt = ctx->dt, y = ctx->y_last, t, za, fo[3], rot[9], M[9], Rn[9];
    int i;
    memset(c, 0, sizeof cc);
    c->acc = ctx->acc;
    c->k = ctx->k0;
    c->l6c = ctx->l6c;
    c->lc4 = ctx->lc4;

    t = F(D(RPM) / D(RPM_MAX) - 1.2);
    if (t > 0.0) {
        double q = F(dt * t);
        SET(0x145, D(0x145) - q * -0.1);
        if (G16(2 * GEAR) != 0)
            SET(0x14d, D(0x14d) - q * -0.05);
    }
    t = F(D(0xa0) - 0.8);
    if (t > 0.0)
        SET(0x145, D(0x145) - ((fabs(y * 0.5) / D(0x97) - -0.5) * ((D(RPM) / D(RPM_MAX) * dt) * t)) * -0.2);
    t = F(y / D(0x97));
    if (t < -1.0 || t > 1.0) {
        if (t < 0.0)
            t = F(F(t - -1.0) * -2.0);
        else
            t = F(t - 1.0);
        SET(0x14d, D(0x14d) - ((D(RPM) / D(RPM_MAX) * t) * dt) * -0.015);
    }

    if (!(U(FLAGS) & 0xf)) {
        SETU(FLAGS, U(FLAGS) & ~0x400u);
        SET(0x6a, 0.0);
    } else {
        ground(car, c, dt);
    }

    for (i = 0; i < 3; i++)
        SET(POS + i, D(POS + i) - (dt * D(VEL + i)) * -10.0);
    za = D(Z_FRONT);
    fo[0] = F(za * R(2)); fo[1] = F(za * R(5)); fo[2] = F(za * R(8));
    n2_rot_euler(F(dt * D(0x48)), F(dt * D(0x49)), F(dt * D(0x4a)), rot);
    for (i = 0; i < 9; i++)
        M[i] = R(i);
    n2_mat_mul(M, rot, Rn);
    for (i = 0; i < 9; i++)
        SET(ROT + i, Rn[i]);
    if ((U(FLAGS) & 0x400) || S(0xb0) < 0.0f) {
        double dy = F(za * R(5) - fo[1]), dz;
        SET(POS, D(POS) - (za * R(2) - fo[0]));
        dz = F(za * R(8) - fo[2]);
        SET(POS + 1, D(POS + 1) - dy);
        SET(POS + 2, D(POS + 2) - dz);
    }
    n2_contacts(car, c);
    n2_points(car, c, ctx);
    n2_wheels(car, c, ctx);
    n2_suspension(car, c, ctx);
    n2_body_from_wheels(car, c, ctx);
    n2_spring_lengths(car, c);
    n2_skids(car, c);
    n2_dust(car, c, ctx);
    n2_wheel_spin(car, c, ctx);
    n2_step_tail(car, c, ctx);
}

/* the whole step 0x431a80 for one car (void __cdecl physics(float *car, float dt)) */
N2_API void __cdecl n2_physics_step(uint32_t car, float dt)
{
    n2_ctx ctx;
    float dts;
    double acc = 0.0, y_last = 0.0;
    int i;
    union { int32_t i; float f; } ten;
    memset(&ctx, 0, sizeof ctx);
    ctx.flags0 = U(FLAGS);
    for (i = 0; i < 3; i++) {
        ctx.pos0[i] = D(POS + i);
        ctx.vel0[i] = D(VEL + i);
    }
    dts = step_begin(car, dt, ctx.corners);
    for (i = 0; i < 10; i++)
        acc = n2_substep(car, dts, acc, &y_last);
    ctx.dt = (double)dt;
    ctx.y_last = y_last;
    ctx.acc = acc;
    ten.i = 10;                       /* [esp+0x84]: the sub-step counter left on the stack */
    ctx.k0 = ten.f;
    n2_step_end(car, &ctx);
}
