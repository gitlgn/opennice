/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - physics step: wheels, suspension, body from the wheels, skid
 * marks, dust, wheel spin, step tail and grid_place (C port of tools/physics.py).
 */
#include <math.h>
#include "physics.h"

#define ROAD_BASE   0x4b2fb0u
#define ROAD_COUNT  0x4b2e70u
#define ROAD_SIZE   0x68u
#define ROAD_POLYS  0x4b2d90u
#define POLY_SIZE   0x4cu
#define G_SURF      0x4d405cu
#define G_FX_CAR    0x4af498u
#define G_ITEM_COUNT 0x4c47f4u
#define ITEMS       0x4c3998u
#define ITEM_SIZE   0x48u
#define ITEM_SLOTS  32
#define HIT_COUNTS  0x4b4u
#define G_TRI       0x4a7288u
#define G_HIT_OBJ   0x4a730cu
#define SKID        0x57cu
#define SKID_SIZE   0x68u

#define R(i) D(ROT + (i))

static void rot_get(uint32_t car, double Rm[9])
{
    int i;
    for (i = 0; i < 9; i++)
        Rm[i] = R(i);
}

static int wbase(int w) { return !(w & 2) ? HALF_TRACK : HALF_TRACK + 3; }

/* ------------------------------------------------------------ track items */
static void hit_count(int car_i, int other, int add)
{
    uint32_t a = CARS + CAR_SIZE * (uint32_t)car_i + HIT_COUNTS + 2u * (uint32_t)other;
    n2_put_i16(a, (int16_t)(n2_i16(a) + add));
}

/* 0x4382c1..0x43851a */
static void items(uint32_t car, int w, uint32_t bit, const double out[3])
{
    int me = I4(0), left = n2_i32(G_ITEM_COUNT), i;
    for (i = 0; i < ITEM_SLOTS; i++) {
        uint32_t it = ITEMS + ITEM_SIZE * (uint32_t)i;
        int kind = n2_i16(it), owner;
        if (kind < 0)
            continue;
        owner = n2_i16(it + 4);
        if (!(owner == me && !(n2_f32(it + 0x20) > 1.0))) {
            double dx = F(n2_f32(it + 0x14) - out[0]);
            double dy = F(n2_f32(it + 0x18) - out[1]);
            double dz = F(n2_f32(it + 0x1c) - out[2]);
            if (((dx * dx) + (dy * dy)) + (dz * dz) < 256.0) {
                if (kind == 0) {
                    if (!(S(0x6f) > 0.0f)) {
                        SET(0x6f, 5.0);
                        if (n2_u32(it + 8) == 0)
                            n2_put_i16(it + 2, (int16_t)(n2_i16(it + 2) + 1));
                        else
                            n2_fx_item_effect(n2_u32(it + 0xc));
                        hit_count(me, owner, 5);
                        hit_count(owner, me, -5);
                        return;
                    }
                } else if (!(U(FLAGS) & bit)) {
                    SETU(FLAGS, U(FLAGS) | bit);
                    if (me == n2_i32(G_FX_CAR)) {
                        n2_put_f32(0x4ab880, 4.0);
                        n2_put_u32(0x4ab808, 0x46d7a0);
                    }
                    n2_fx_item_hit(car, w, out);
                    hit_count(me, owner, 10);
                    hit_count(owner, me, -15);
                }
            }
        }
        left -= 1;
        if (left == 0)
            return;
    }
}

/* 0x4380ec..0x43851a: wheel w touches road polygon poly at out */
static void wheel_ground(uint32_t car, n2_c *c, int w, int side, int poly, double out[3], const double Rm[9])
{
    uint32_t bit = 0x8000u << side;
    double bump;
    if (U(FLAGS) & bit) {
        bump = F(-0.3);
    } else {
        int typ = n2_i16(n2_u32(ROAD_POLYS) + POLY_SIZE * (uint32_t)poly + 2);
        if (typ >= 0) {
            uint32_t sf = G_SURF + 24u * (uint32_t)typ;
            bump = n2_f32(sf);
            SET(0x6c, n2_f32(sf + 4) + D(0x6c));
            c->n_surf += 1;
            SET(0x6d, n2_f32(sf + 8) + D(0x6d));
        } else {
            bump = 0.0;
        }
    }
    if (bump != 0.0) {
        double sc = n2_f32(0x4c5afc), ax, az, k;
        ax = F(n2_fmod(out[0] * 0.5, sc));
        az = F(n2_fmod(out[2] * 0.4, sc));
        k = F((n2_sin(ax) + n2_sin(az)) * 0.5);
        k = F(bump * k);
        k = F(bump + k);
        out[0] = F(k * Rm[1] + out[0]);
        out[1] = F(k * Rm[4] + out[1]);
        out[2] = F(k * Rm[7] + out[2]);
    }
    SETU(0xc2 + 4 * w, poly);
    SET(0xc4 + 4 * w, F(n2_f64(0x4a72f8)));
    SET(0xc5 + 4 * w, F(n2_f64(0x4a7300)));
    SETU(0xc3 + 4 * w, n2_i32(G_TRI));
    SETU(FLAGS, U(FLAGS) | (1u << w));
    if (n2_i32(G_ITEM_COUNT) > 0)
        items(car, w, bit, out);
}

/* 0x435b8c..0x435fd8 */
void n2_wheels(uint32_t car, n2_c *c, const n2_ctx *ctx)
{
    double dt = ctx->dt, Rm[9];
    int w;
    rot_get(car, Rm);
    SET(0x6d, 0.0);
    SET(0x6c, 0.0);
    c->n_surf = 0;
    for (w = 0; w < 4; w++) {
        int base = wbase(w), side = w & 1, mode, r;
        double x = D(base), y = D(base + 1), z = D(base + 2), mx, my, mz, h, ext, a[3], b[3];
        const double *cn = ctx->corners[w];
        double *out = c->wheel_hit[w];
        if (!side)
            x = F(-x);
        mx = F((((y * Rm[1]) + (z * Rm[2])) + (x * Rm[0])) + D(POS));
        my = F((((x * Rm[3]) + (z * Rm[5])) + (y * Rm[4])) + D(POS + 1));
        mz = F((((x * Rm[6]) + (y * Rm[7])) + (z * Rm[8])) + D(POS + 2));
        c->wheel_mount[w][0] = mx; c->wheel_mount[w][1] = my; c->wheel_mount[w][2] = mz;
        h = F((((cn[1] - my) * Rm[4]) + ((cn[2] - mz) * Rm[7])) + (cn[0] - mx) * Rm[1]);
        if (h < 0.0)
            h = 0.0;
        h = F(h - -15.0);
        ext = F(D(0x5a) - 0.5);
        a[0] = F(h * Rm[1]) + mx; a[1] = F(h * Rm[4]) + my; a[2] = F(h * Rm[7]) + mz;
        b[0] = F(ext * Rm[1]) + mx; b[1] = F(ext * Rm[4]) + my; b[2] = F(ext * Rm[7]) + mz;
        out[0] = out[1] = out[2] = 0.0;
        mode = S(0xb) > 0.0f ? 2 : 1;
        r = n2_terrain_ray(a, b, out, I4(0x3b), mode);
        if (r >= 0 && n2_i32(G_HIT_OBJ) >= 0)
            SETU(FLAGS, U(FLAGS) | 0x4000);
        if (r < 0) {
            double L = D(0x5a);
            out[0] = F(L * Rm[1] + mx);
            out[1] = F(L * Rm[4] + my);
            out[2] = F(L * Rm[7] + mz);
            CPY(0x55 + w, 0x5a, 1);
            SETU(FLAGS, U(FLAGS) & ~(1u << w));
            continue;
        }
        wheel_ground(car, c, w, side, r, out, Rm);
    }
    if (S(0x6f) > 0.0f) {
        double t = F(D(0x6f) - dt);
        SET(0x6f, t >= 0.0 ? t : 0.0);
        SET(0x6c, F(0.1));
        SET(0x6d, 0.0);
    } else {
        if (c->n_surf == 0) {
            SET(0x6c, 1.0);
        } else {
            SET(0x6c, D(0x6c) / F((double)c->n_surf));
            SET(0x6d, D(0x6d) * 0.25);
        }
        if (U(FLAGS) & 0x8000)
            SET(0x6c, D(0x6c) * 0.7);
        if (U(FLAGS) & 0x10000)
            SET(0x6c, D(0x6c) * 0.7);
    }
    {
        double t = F(D(0x146) - 0.5);
        if (t > 0.0)
            SET(0x6c, (1.0 - t) * D(0x6c));
    }
}

/* 0x435fd8..0x43663a */
void n2_suspension(uint32_t car, n2_c *c, const n2_ctx *ctx)
{
    double dt = ctx->dt, Rm[9], up[3], grav;
    int w, i;
    rot_get(car, Rm);
    up[0] = Rm[1]; up[1] = Rm[4]; up[2] = Rm[7];
    grav = F(dt * -9.81);
    for (w = 0; w < 4; w++) {
        int base = wbase(w), bottom;
        double x = D(base), y = D(base + 1), z = D(base + 2), Fv[3], a98, vup, *hit = c->wheel_hit[w];
        double dx, dy, dz, ln, k;
        if (!(w & 1))
            x = F(-x);
        Fv[0] = 0.0; Fv[1] = grav; Fv[2] = 0.0;
        a98 = F((-((z * D(0x48)) + (x * D(0x4a)))) * 0.1);
        vup = F((((D(VEL + 1) * Rm[4]) + (D(VEL) * Rm[1])) + (Rm[7] * D(VEL + 2))) + a98);
        dx = F((hit[0] - (((y * Rm[1]) + (z * Rm[2])) + (x * Rm[0]))) - D(POS));
        dy = F((hit[1] - (((x * Rm[3]) + (z * Rm[5])) + (y * Rm[4]))) - D(POS + 1));
        dz = F((hit[2] - (((x * Rm[6]) + (y * Rm[7])) + (z * Rm[8]))) - D(POS + 2));
        ln = F(((Rm[4] * dy) + (Rm[1] * dx)) + (Rm[7] * dz));
        if ((float)ln < S(0x5a)) {
            ln = D(0x5a);
            SETU(FLAGS, U(FLAGS) & ~(1u << w));
        }
        bottom = (float)ln > S(0x5b);
        if (bottom)
            ln = D(0x5b);
        if (U(FLAGS) & (1u << w)) {
            double t, t2, ramp;
            if (!bottom) {
                k = F((ln - D(0x55 + w)) / dt);
                c->susp_rate[w] = F(k / (D(0x5b) - D(0x5a)));
                k = F(k < 0.0 ? 1.0 - sqrt(1.0 - k) : sqrt(k - -1.0) - 1.0);
                t = F((D(0x14c) - 0.5) * 1.8);
                if (t < 0.0)
                    t = 0.0;
                if (t > 0.9)
                    t = F(0.9);
                t = F((1.0 - t) * D(0x60));
                k = F(((dt * t) * k) * 1.5);
                if (fabs(k) > fabs(vup * 0.9))
                    k = F((-vup) * 0.9);
                if (!(ctx->flags0 & (1u << w)) && S(0xb) == 0.0f) {
                    double hv = F(vup * D(0x60));
                    if (hv < 0.0)
                        hv = F(-hv);
                    if (hv > 7.0) {
                        hv = F(hv - 2.0);
                        SET(0x14c, D(0x14c) - (hv / (D(0x5b) - D(0x5a))) * -5e-05);
                    }
                }
            } else {
                k = F(-vup);
                c->susp_rate[w] = F(k / (D(0x5b) - D(0x5a)));
                if (k < 0.0)
                    k = 0.0;
            }
            t = F(ln - D(0x5a));
            t2 = t * t;
            ramp = F(dt - 0.05);
            for (i = 0; i < 3; i++)
                Fv[i] = F(up[i] * k + Fv[i]);
            k = F((t2 * D(0x54)) * dt);
            if (ramp > 0.0) {
                ramp = F(ramp * 20.0);
                if (ramp > 1.0)
                    ramp = 1.0;
                k = F((1.0 - ramp * 0.5) * k);
            }
            for (i = 0; i < 3; i++)
                Fv[i] = F(up[i] * k + Fv[i]);
        } else {
            Fv[0] = 0.0;
            Fv[1] = F(grav * n2_f32(0x4ab8a8));
            Fv[2] = 0.0;
        }
        for (i = 0; i < 3; i++) {
            c->wheel_force[w][i] = Fv[i];
            c->wheel_base[w][i] = F(hit[i] - ln * up[i]);
        }
        SET(0x55 + w, ln);
    }
    if (!(U(FLAGS) & 0xf)) {
        SET(0x48, D(0x48) - c->acc);
        SET(0x4a, D(0x4a) - c->l6c);
    }
}

/* 0x4145e0 */
static void unit_neg(double x, double y, double z, double o[3])
{
    double inv = 1.0 / sqrt(((x * x) + (y * y)) + (z * z));
    o[0] = F(-(inv * x));
    o[1] = F(-(inv * y));
    o[2] = F(-(inv * z));
}

static void orthonormalize(double M[9])
{
    double n[3], p[3], q[3];
    unit_neg(M[6] * M[4] - M[3] * M[7], M[0] * M[7] - M[6] * M[1], M[3] * M[1] - M[0] * M[4], n);
    M[2] = n[0]; M[5] = n[1]; M[8] = n[2];
    unit_neg(n[2] * M[3] - n[1] * M[6], n[0] * M[6] - n[2] * M[0], n[1] * M[0] - n[0] * M[3], p);
    M[1] = p[0]; M[4] = p[1]; M[7] = p[2];
    unit_neg(p[2] * n[1] - p[1] * n[2], p[0] * n[2] - p[2] * n[0], p[1] * n[0] - p[0] * n[1], q);
    M[0] = q[0]; M[3] = q[1]; M[6] = q[2];
}

static double half(const double B[4][3], int a, int b, int i) { return F((B[a][i] + B[b][i]) * 0.5); }

/* 0x43663a..0x436da4 */
void n2_body_from_wheels(uint32_t car, n2_c *c, const n2_ctx *ctx)
{
    double dt = ctx->dt, Rm[9], up[3], avg[3] = {0.0, 0.0, 0.0}, nv[3], gain, X[3], Z[3], Y[3], front[3], M[9], n, zf;
    uint32_t flags;
    int w, i;
    rot_get(car, Rm);
    up[0] = Rm[1]; up[1] = Rm[4]; up[2] = Rm[7];
    for (w = 0; w < 4; w++) {
        double *wf = c->wheel_force[w];
        avg[0] = F(wf[0] + avg[0]);
        avg[1] = F(avg[1] + wf[1]);
        avg[2] = F(wf[2] + avg[2]);
    }
    for (i = 0; i < 3; i++)
        avg[i] = F(avg[i] * 0.25);
    nv[0] = F(avg[0] + D(VEL)); nv[1] = F(avg[1] + D(VEL + 1)); nv[2] = F(avg[2] + D(VEL + 2));
    if (dt > 0.05) {
        double v0 = F(((up[0] * D(VEL)) + (up[1] * D(VEL + 1))) + (up[2] * D(VEL + 2)));
        double v1 = F(((up[0] * nv[0]) + (up[1] * nv[1])) + (up[2] * nv[2]));
        if (!(v0 * v1 >= 0.0)) {
            double k = F(F(dt - 0.05) * 10.0);
            if (k > 0.5)
                k = 0.5;
            v1 = F(k * v1);
            for (i = 0; i < 3; i++)
                nv[i] = F(nv[i] - up[i] * v1);
        }
    }
    for (i = 0; i < 3; i++)
        SET(VEL + i, nv[i]);
    gain = n2_i32(0x4d8168) == 1 ? 1.0 : F(0.2);
    flags = U(FLAGS);
    for (w = 0; w < 4; w++) {
        int base = wbase(w);
        double x = D(base), z = D(base + 2), *Fv = c->wheel_force[w], d, pitch, roll, p48, p4a, t;
        if (!(w & 1))
            x = F(-x);
        d = F(F((((Fv[0] - avg[0]) * up[0]) + ((Fv[1] - avg[1]) * up[1])) + ((Fv[2] - avg[2]) * up[2])) * 0.9);
        pitch = F(d / z);
        roll = F(d / x);
        p48 = F(D(0x48) - pitch);
        SET(0x48, p48);
        p4a = F(D(0x4a) - roll);
        SET(0x4a, p4a);
        if (flags & 3) {
            t = F(c->lbc - (((roll / dt) * gain) * 0.1));
            c->lbc = F(t - (((c->k * gain) * p4a) * D(0x6c)));
        }
        if (flags & 0xf) {
            t = F(c->lc4 - ((pitch / dt) * 0.1));
            c->lc4 = F(t - p48);
        }
    }
    for (i = 0; i < 3; i++)
        X[i] = F(half(c->wheel_base, 1, 3, i) - half(c->wheel_base, 0, 2, i));
    n = F(sqrt(((X[0] * X[0]) + (X[1] * X[1])) + (X[2] * X[2])));
    for (i = 0; i < 3; i++)
        X[i] = F(X[i] / n);
    for (i = 0; i < 3; i++)
        front[i] = half(c->wheel_base, 0, 1, i);
    for (i = 0; i < 3; i++)
        Z[i] = F(front[i] - half(c->wheel_base, 2, 3, i));
    n = F(sqrt(((Z[0] * Z[0]) + (Z[1] * Z[1])) + (Z[2] * Z[2])));
    for (i = 0; i < 3; i++)
        Z[i] = F(Z[i] / n);
    Y[0] = F((Z[1] * X[2]) - (Z[2] * X[1]));
    Y[1] = F((Z[2] * X[0]) - (Z[0] * X[2]));
    Y[2] = F((Z[0] * X[1]) - (Z[1] * X[0]));
    M[0] = X[0]; M[1] = Y[0]; M[2] = Z[0];
    M[3] = X[1]; M[4] = Y[1]; M[5] = Z[1];
    M[6] = X[2]; M[7] = Y[2]; M[8] = Z[2];
    orthonormalize(M);
    for (i = 0; i < 9; i++)
        SET(ROT + i, M[i]);
    zf = D(Z_FRONT);
    for (i = 0; i < 3; i++) {
        double d = F((front[i] - Z[i] * zf) - D(POS + i));
        SET(POS + i, d + D(POS + i));
    }
}

/* 0x436da4..0x436f33 */
void n2_spring_lengths(uint32_t car, n2_c *c)
{
    double Rm[9];
    int w, i;
    rot_get(car, Rm);
    for (w = 0; w < 4; w++) {
        int base = wbase(w);
        double x = D(base), y = D(base + 1), z = D(base + 2), *hit = c->wheel_hit[w], dx, dy, dz, ln;
        for (i = 0; i < 3; i++)
            SET(0xd2 + 3 * w + i, c->wheel_base[w][i]);
        if (!(w & 1))
            x = F(-x);
        dx = F(hit[0] - ((((y * Rm[1]) + (z * Rm[2])) + (x * Rm[0])) + D(POS)));
        dy = F(hit[1] - ((((x * Rm[3]) + (z * Rm[5])) + (y * Rm[4])) + D(POS + 1)));
        dz = F(hit[2] - ((((x * Rm[6]) + (y * Rm[7])) + (z * Rm[8])) + D(POS + 2)));
        ln = F(((Rm[4] * dy) + (Rm[1] * dx)) + (Rm[7] * dz));
        if ((float)ln < S(0x5a))
            ln = D(0x5a);
        else if ((float)ln > S(0x5b))
            ln = D(0x5b);
        SET(0x55 + w, ln);
    }
}

/* ------------------------------------------------------------ skid marks */
/* 0x411dd0 */
static void skid_emit(uint32_t car, int w)
{
    uint32_t o = SKID + SKID_SIZE * (uint32_t)w;
    if (n2_i16(car + o) == 2) {
        int n = n2_i32(0x4a3a74), slot;
        if (n < 0x80) {
            slot = n;
            n2_put_u32(0x4a3a74, (uint32_t)(n + 1));
        } else {
            slot = n2_i32(0x49ca88);
            n2_put_u32(0x49ca88, (uint32_t)(slot + 1 < 0x80 ? slot + 1 : 0));
        }
        n2_put_u32(0x4ab810, n2_u32(0x4ab810) + 1);
        n2_copy(0x4a1450u + 76u * (uint32_t)slot, car + o + 4, 76);
        n2_fx_skid(slot);
    }
    n2_put_i16(car + o, 0);
}

static void skid_restart(uint32_t car, int k, int o2, int poly, uint32_t pn, const double hit[3])
{
    int i;
    SETG16(o2 + 1, poly);
    SET(k + 1, n2_f32(pn + 0x10));
    SET(k + 2, n2_f32(pn + 0x14));
    SET(k + 3, n2_f32(pn + 0x18));
    for (i = 0; i < 3; i++)
        SET(k + 0x17 + i, hit[i]);
}

/* 0x436f33..0x4374a0 */
void n2_skids(uint32_t car, n2_c *c)
{
    uint32_t polys = n2_u32(ROAD_POLYS);
    int w, i;
    for (w = 0; w < 4; w++) {
        int o = (int)(SKID + SKID_SIZE * (uint32_t)w), k = o / 4, o2 = o / 2, state = G16(o2), on, poly, typ;
        double alpha, *hit = c->wheel_hit[w], last[3], d[3], ln, n10, n14, n18, wd, side[3], p[3], same, dot;
        uint32_t pn;
        on = (float)(D(0x61) * 1.1) < S(0x6a) && (U(FLAGS) & (1u << w))
             && (w >= 2 || (n2_i32(0x4990c0) == 1 && !(U(FLAGS) & 0x400)));
        if (!on) {
            if (state != 0) {
                SET(k + 0xf, 0.0);
                SET(k + 0x13, 0.0);
                skid_emit(car, w);
            }
            continue;
        }
        alpha = F(D(0x6a) / (D(0x61) * (w < 2 ? 12.0 : 8.0)));
        if (alpha > 1.0)
            alpha = 1.0;
        poly = I4(0xc2 + 4 * w);
        pn = polys + POLY_SIZE * (uint32_t)poly;
        if (state == 0) {
            SETG16(o2, 1);
            skid_restart(car, k, o2, poly, pn, hit);
            continue;
        }
        for (i = 0; i < 3; i++)
            last[i] = D(k + 0x17 + i);
        for (i = 0; i < 3; i++)
            d[i] = F(hit[i] - last[i]);
        ln = F(sqrt(((d[0] * d[0]) + (d[1] * d[1])) + (d[2] * d[2])));
        n10 = D(k + 1); n14 = D(k + 2); n18 = D(k + 3);
        for (i = 0; i < 3; i++)
            d[i] = F(d[i] / ln);
        typ = G16(0x32);
        wd = F(n2_f32(0x4af554u + 28u * (uint32_t)typ) * D(0x24));
        side[0] = F(((n14 * d[2]) - (n18 * d[1])) * wd);
        side[1] = F(((n18 * d[0]) - (n10 * d[2])) * wd);
        side[2] = F(((n10 * d[1]) - (n14 * d[0])) * wd);
        if (state == 1) {
            SETG16(o2, 2);
            for (i = 0; i < 3; i++)
                SET(k + 0x14 + i, d[i]);
            p[0] = F(last[0] - n10 * -0.1); p[1] = F(last[1] - n14 * -0.1); p[2] = F(last[2] - n18 * -0.1);
            for (i = 0; i < 3; i++) {
                SET(k + 4 + i, F(p[i] + side[i]));
                SET(k + 8 + i, F(p[i] - side[i]));
            }
            SET(k + 7, 0.0);
            SET(k + 0xb, 0.0);
            CPY(k + 0x10, k + 4, 4);
            CPY(k + 0xc, k + 8, 4);
            continue;
        }
        p[0] = F(hit[0] - n10 * -0.1); p[1] = F(hit[1] - n14 * -0.1); p[2] = F(hit[2] - n18 * -0.1);
        for (i = 0; i < 3; i++) {
            SET(k + 0xc + i, F(p[i] - side[i]));
            SET(k + 0x10 + i, F(p[i] + side[i]));
        }
        SET(k + 0xf, alpha);
        SET(k + 0x13, alpha);
        if (poly == G16(o2 + 1))
            same = 1.0;
        else
            same = F(((n2_f32(pn + 0x14) * n14) + (n2_f32(pn + 0x10) * n10)) + (n2_f32(pn + 0x18) * n18));
        dot = F(((D(k + 0x14) * d[0]) + (D(k + 0x15) * d[1])) + (D(k + 0x16) * d[2]));
        if (ln > 8.0 || dot < 0.95 || same < 0.98) {
            skid_emit(car, w);
            skid_restart(car, k, o2, poly, pn, hit);
            SETG16(o2, 2);
            for (i = 0; i < 3; i++)
                SET(k + 0x14 + i, d[i]);
            CPY(k + 4, k + 0x10, 4);
            CPY(k + 8, k + 0xc, 4);
        }
    }
}

/* ------------------------------------------------------------ dust */
/* 0x411c30 */
static int tex_color(int poly, double u, double v, int tri)
{
    uint32_t q = n2_u32(ROAD_POLYS) + POLY_SIZE * (uint32_t)poly, b, cc, tex;
    int typ = n2_i16(q + 2), idx, fmt;
    double au, av, bu, bv, cu, cv, dv, du, tv, tu;
    unsigned col;
    if (typ < 0)
        return n2_u16(q + 6);
    au = n2_f32(q + 0x20); av = n2_f32(q + 0x24);
    if (tri == 0) { b = q + 0x2c; cc = q + 0x38; } else { b = q + 0x38; cc = q + 0x44; }
    bu = n2_f32(b); bv = n2_f32(b + 4); cu = n2_f32(cc); cv = n2_f32(cc + 4);
    dv = F(cv - av);
    du = F(cu - au);
    tv = F(((bv - av) * u) + av);
    tu = F(((bu - au) * u) + au);
    tv = F(((dv * v) + tv) * 256.0);
    tu = F(((du * v) + tu) * 256.0);
    idx = ((n2_ftol(tv) & 0xff) << 8) + (n2_ftol(tu) & 0xff);
    tex = 0x534330u + 52u * (uint32_t)typ;
    fmt = n2_i16(tex + 0xe);
    if (fmt == 0)
        col = n2_u16(n2_u32(tex + 0x14) + 2u * (uint32_t)idx);
    else if (fmt == 2)
        col = n2_u16(0x52bc20u + 2u * (uint32_t)((typ << 8) + n2_u8(n2_u32(tex + 0x14) + (uint32_t)idx)));
    else
        return 0xffff;
    return (int)(((col & 0x7fe0) << 1) | (col & 0x1f));
}

/* 0x411350 */
void n2_spawn_particle(double x, double y, double z, double vx, double vy, double vz,
                       double size, double life, int color)
{
    uint32_t p = 0;
    int slot, r;
    float v[8];
    if (n2_u32(0x4e2cf8) == 0 || n2_i32(0x4a3a7c) == 0x100)
        return;
    for (slot = 0; slot < 256; slot++) {
        p = 0x49cc50u + 0x30u * (uint32_t)slot;
        if (n2_u16(p) == 0)
            break;
    }
    if (slot == 256)
        return;
    n2_put_u32(0x4a3a7c, n2_u32(0x4a3a7c) + 1);
    n2_put_u32(0x4ab870, n2_u32(0x4ab870) + 1);
    n2_put_i16(p, 1);
    n2_put_i16(p + 2, (int16_t)(color & 0xffff));
    n2_put_f32(p + 0x2c, F(F((double)((n2_rand() & 0x1f) - 0xf)) * 0.05));
    r = n2_rand() & 0x1f;
    v[0] = (float)x; v[1] = (float)y; v[2] = (float)z; v[3] = (float)vx;
    v[4] = (float)vy; v[5] = (float)vz; v[6] = (float)size; v[7] = (float)life;
    n2_wr(p + 4, v, 32);
    n2_put_f32(p + 0x24, life);
    n2_put_f32(p + 0x28, F(F((double)r) * 0.1));
    n2_fx_particle(p);
}

/* 0x4374a0..0x437a60 */
void n2_dust(uint32_t car, n2_c *c, const n2_ctx *ctx)
{
    double dt = ctx->dt, Rm[9];
    uint32_t g724 = n2_u32(0x485724);
    int w, i;
    rot_get(car, Rm);
    for (w = 0; w < 4; w++) {
        double rise = F(F(5.0 - fabs(D(0x8e)) * -1.2) * 0.5), life, rate = 0.0, P[3], d[3], sp, dist, k, run;
        double *hit = c->wheel_hit[w];
        int poly, typ, ok, color = 0;
        uint32_t sf;
        if (g724)
            rise = F(rise * 0.7);
        life = F(80.0 / fabs(D(0x8e) - -50.0));
        if (life < 0.35)
            life = F(0.35);
        poly = I4(0xc2 + 4 * w);
        typ = n2_i16(n2_u32(ROAD_POLYS) + POLY_SIZE * (uint32_t)poly + 2);
        if (typ < 0)
            typ = 0;
        sf = 0x4d4050u + 24u * (uint32_t)typ;
        ok = !((float)n2_f32(sf) > S(0x6a)) && (U(FLAGS) & (1u << w))
             && (w >= 2 || (n2_i32(0x4990c0) == 1 && !(U(FLAGS) & 0x400)));
        if (ok) {
            if (!(U(FLAGS) & 0x400)) {
                color = g724 == 0 ? tex_color(poly, D(0xc4 + 4 * w), D(0xc5 + 4 * w), I4(0xc3 + 4 * w)) : 0x8410;
                rate = F(n2_f32(sf + 4) + F(sqrt(D(0x6a)) * n2_f32(sf + 8)));
            } else {
                color = g724 ? 0x8410 : 0xffff;
                rate = 100.0;
            }
            ok = rate > 1.0;
        }
        if (!ok) {
            SETU(FLAGS, U(FLAGS) & ~(0x40u << w));
            continue;
        }
        for (i = 0; i < 3; i++)
            P[i] = D(CORNER + 3 * w + i);
        for (i = 0; i < 3; i++)
            d[i] = F(hit[i] - P[i]);
        sp = F(500.0 / rate);
        dist = F(sqrt(((d[0] * d[0]) + (d[1] * d[1])) + (d[2] * d[2])));
        if (sp > dist) {
            double t;
            if (!(U(FLAGS) & 0x400))
                continue;
            t = F(dt + D(0xbd + w));
            SET(0xbd + w, t);
            if (t < 0.2)
                continue;
            if (dist < 1.0)
                dist = 1.0;
            sp = dist;
        }
        SET(0xbd + w, 0.0);
        k = F(sp / dist);
        for (i = 0; i < 3; i++)
            d[i] = F(d[i] * k);
        run = sp;
        for (;;) {
            double size, lt, vx, vy, vz;
            for (i = 0; i < 3; i++)
                P[i] = F(d[i] + P[i]);
            run = F(run + sp);
            size = F(F(F((double)(n2_rand() & 0xff)) / 128.0) - 1.0);
            size = F(size - -2.5);
            if (g724)
                size = F(size + size);
            lt = F(F(F((double)(n2_rand() & 0xf)) / 150.0) + life);
            if (!(U(FLAGS) & 0x400)) {
                vz = F(D(VEL + 2) * 5.0);
                vy = F(rise - D(VEL + 1) * -5.0);
                vx = F(D(VEL) * 5.0);
            } else {
                vz = F((D(VEL + 2) * 5.0) - Rm[8] * 10.0);
                vy = F((rise - D(VEL + 1) * -5.0) - Rm[5] * 10.0);
                vx = F((D(VEL) * 5.0) - Rm[2] * 10.0);
            }
            n2_spawn_particle(P[0], F(P[1] - -2.0), P[2], vx, vy, vz, size, lt, color);
            if (!(run < dist))
                break;
        }
        for (i = 0; i < 3; i++)
            SET(CORNER + 3 * w + i, P[i]);
    }
}

/* ------------------------------------------------------------ wheel spin, tail */
/* 0x437a60..0x437c9d */
void n2_wheel_spin(uint32_t car, n2_c *c, const n2_ctx *ctx)
{
    double Rm[9], rot[9], W[9], sc = n2_f32(0x4c5afc);
    int w;
    (void)c;
    rot_get(car, Rm);
    n2_rot_euler(0.0, D(0x5f), 0.0, rot);
    n2_mat_mul(Rm, rot, W);
    for (w = 0; w < 4; w++) {
        double a, v;
        if (w >= 2 && ((U(FLAGS) & 0x400) || !(U(FLAGS) & 0xc))) {
            a = D(WHEEL);
        } else {
            int base = w < 2 ? HALF_TRACK : HALF_TRACK + 3;
            double x = D(base), z = D(base + 2), dx, dy, dz, fw[3];
            const double *cn = ctx->corners[w];
            if (!(w & 1))
                x = F(-x);
            dx = F((((z * Rm[2]) + (x * Rm[0])) + D(POS)) - cn[0]);
            dy = F((((x * Rm[3]) + (z * Rm[5])) + D(POS + 1)) - cn[1]);
            dz = F((((x * Rm[6]) + (z * Rm[8])) + D(POS + 2)) - cn[2]);
            if (w < 2) { fw[0] = W[2]; fw[1] = W[5]; fw[2] = W[8]; }
            else { fw[0] = Rm[2]; fw[1] = Rm[5]; fw[2] = Rm[8]; }
            a = F(((dz * fw[2]) + (dy * fw[1])) + (dx * fw[0]));
        }
        a = F(a / D(WHEEL_RADIUS));
        a = F(a >= 0.0 ? n2_fmod(a, sc) : -n2_fmod(-a, sc));
        v = F(a + D(0x64 + w));
        SET(0x64 + w, v);
        if (v < 0.0)
            SET(0x64 + w, F(sc + v));
        if (S(0x64 + w) >= (float)sc)
            SET(0x64 + w, D(0x64 + w) - sc);
    }
}

/* 0x424be0 */
static double track_delta(uint32_t car, double x)
{
    double lap = n2_f32(0x4af530), d = F(x - D(0xc));
    if (d < -lap * 0.5)
        d = F(d + lap);
    if (lap * 0.5 < d)
        d = F(d - lap);
    return d;
}

/* 0x437c9d..0x43851f */
void n2_step_tail(uint32_t car, n2_c *c, const n2_ctx *ctx)
{
    double dt = ctx->dt, d[3], dist, t, v[3], a[3];
    int me = I4(0), i;
    for (i = 0; i < 3; i++)
        d[i] = F(D(POS + i) - ctx->pos0[i]);
    dist = F(sqrt(((d[0] * d[0]) + (d[1] * d[1])) + (d[2] * d[2])) * 0.1);
    if (me == n2_i32(0x4ab8c0))
        n2_put_f64(0x4ab8a0, dist + n2_f64(0x4ab8a0));
    n2_put_f64(car + 0xa0, dist + n2_f64(car + 0xa0));
    t = F(dt + D(0xaf));
    SET(0xaf, t);
    if (t > 2.0) {
        n2_grid_place(car, I4(0x10f));
    } else {
        int ok = 1;
        if (!(U(FLAGS) & 0xf)) {
            double ry = F(n2_f32(n2_u32(ROAD_BASE) + ROAD_SIZE * (uint32_t)I4(0x3b) + 4) - 10.0);
            if (!((float)ry <= S(POS + 1)))
                ok = 0;
            if ((U(FLAGS) & 0x800) && S(ROT + 4) < 0.0f)
                ok = 0;
        }
        if (n2_i32(0x4ab894) != 4 && (U(FLAGS) & 0x20000)
                && (float)n2_f32(0x4b2d9c) < S(0x105) && S(0x105) < (float)n2_f32(0x4b2da0)) {
            if (track_delta(car, n2_f32(0x4b2d50)) < 0.0 && track_delta(car, n2_f32(0x4b2d68)) > 0.0)
                ok = 0;
        }
        if (ok)
            SET(0xaf, 0.0);
    }
    for (i = 0; i < 3; i++)
        v[i] = D(VEL + i);
    SET(0x8e, F(sqrt(((v[0] * v[0]) + (v[1] * v[1])) + (v[2] * v[2]))));
    for (i = 0; i < 3; i++)
        a[i] = F(v[i] - ctx->vel0[i]);
    if (dt > 0.0)
        for (i = 0; i < 3; i++)
            a[i] = F(a[i] / dt);
    for (i = 0; i < 3; i++)
        SET(0x4b + i, a[i]);
    if (n2_u32(0x4d4ae0) != 0 && me == n2_i32(0x4ab8c0)) {
        int ks[2] = {0xab, 0xac}, j;
        double g, x, y;
        for (j = 0; j < 2; j++) {
            if (S(ks[j]) > 1.0f)
                SET(ks[j], 1.0);
            if (S(ks[j]) < -1.0f)
                SET(ks[j], -1.0);
        }
        g = n2_f32(G_DT);
        SET(0xab, D(0xab) - g * D(0xab));
        x = F(c->lbc + D(0xab));
        y = F(D(0xac) - g * D(0xac));
        SET(0xac, y);
        n2_fx_force_feedback(x, y, c->lc4);
    } else {
        SET(0xab, 0.0);
        SET(0xac, 0.0);
    }
}

/* 0x425a80: car onto road point idx (also the start grid and the stuck reset) */
N2_API void __cdecl n2_grid_place(uint32_t car, int idx)
{
    static const int zero[] = {0x45, 0x46, 0x47, 0xab, 0xac, 0x8e, 0x90, 0x9d, 0x48, 0x49, 0x4a, 0xb0, 0x91,
                               0x69, 0x68, 0x6a, 0xaf, 0x5d, 0x5f, 0x5e, 0x100, 0x10e, 0x1, 0x126, 0x6d,
                               0xae, 0xfa, 0x6f, 0x9f, 0x12a};
    static const uint8_t z5[5] = {0};
    uint32_t base = n2_u32(ROAD_BASE), rp;
    int n, k, w;
    double lane, cid, off, M[9], p[3], r;
    if (base == 0)
        return;
    n = n2_i32(ROAD_COUNT);
    if (idx >= n)
        idx = n - 1;
    if (idx < 0)
        idx = 0;
    SETU(0x4, idx); SETU(0x3b, idx); SETU(0x10f, idx);
    SETU(0x110, 0);
    SETU(0xfd, 0xffffffffu);
    rp = base + ROAD_SIZE * (uint32_t)idx;
    SETU(FLAGS, U(FLAGS) & ~0x400u);
    SET(0xc1, 1.0);
    lane = n2_f32(rp + 0x34);
    cid = F((double)I4(0));
    off = F(lane - cid * (lane < 0.0 ? -0.25 : 0.25));
    SETU(0x10c, 0);
    SET(0x10a, off);
    SET(0x10b, off);
    for (k = 0; k < 9; k++)
        M[k] = n2_f32(rp + 0xc + 4u * k);
    for (k = 0; k < 3; k++)
        p[k] = F((M[3 * k] * off + n2_f32(rp + 4u * k)) - M[3 * k + 1] * -9.0);
    for (k = 0; k < 3; k++) {
        SET(POS + k, p[k]);
        SET(POS_PREV + k, p[k]);
    }
    SETU(0xc, n2_i32(rp + 0x30));
    r = D(0x1e);
    for (k = 0; k < 3; k++)
        SET(0x102 + k, F(p[k] - M[3 * k + 2] * r));
    for (k = 0; k < 9; k++) {
        SET(ROT + k, M[k]);
        SET(ROT_PREV + k, M[k]);
    }
    for (k = 0; k < (int)(sizeof zero / sizeof zero[0]); k++)
        SETU(zero[k], 0);
    SETG16(0x110, 1);
    SET(0x89, 900.0);
    SETU(0x111, 0xffffffffu);
    SETU(0x112, 0xffffffffu);
    SETU(0x127, I4(0xc));
    SET(0x6c, 1.0); SET(0x94, 1.0); SET(0x12b, 1.0); SET(0x12c, 1.0);
    SET(0xb, 2.0);
    SET(0x128, 8.0);
    SETG16(0x1ec, 0);
    n2_wr(car + 0x284, z5, 5);
    for (w = 0; w < 4; w++) {
        n2_put_i16(car + 0x57c + 0x68u * (uint32_t)w, 0);
        SETU(0xbd + w, 0);
        SETU(0x55 + w, 0);
        SETU(0x64 + w, 0);
    }
}
