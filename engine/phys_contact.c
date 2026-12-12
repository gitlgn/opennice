/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - physics step: terrain ray, contact list, body points, impulses,
 * damage, sparks and car-car hits (C port of tools/physics.py).
 */
#include <math.h>
#include "physics.h"

#define ROAD_BASE   0x4b2fb0u
#define ROAD_COUNT  0x4b2e70u
#define ROAD_SIZE   0x68u
#define OBJ_BASE    0x4b2e6cu
#define OBJ_COUNT   0x4b2f9cu
#define OBJ_SIZE    0x38u
#define OBJ_TYPES   0x4af550u
#define CONTACTS    0x4a3a88u
#define CONTACT_COUNT 0x4a7308u
#define CONTACT_SIZE 0x38u
#define CONTACT_MAX 256
#define CONTACT_TEMPLATE 0x46e388u
#define CONTACT_TYPE 0x4b2dc4u
#define G_HIT_NX    0x4a7310u
#define G_HIT_NY    0x4a7318u
#define G_HIT_NZ    0x4a7314u
#define G_HIT_OBJ   0x4a730cu
#define G_TRI       0x4a7288u
#define OBJ_VBUF    0x485710u
#define ROAD_VERTS  0x4b2dd0u
#define ROAD_POLYS  0x4b2d90u
#define POLY_SIZE   0x4cu
#define MESHES      0x4af548u
#define G_CAR_HIT   0x4ab884u
#define SPARKS      0x499310u
#define SPARK_SIZE  0x34u
#define SPARK_COUNT 0x4a3a78u
#define SPARK_MAX   256
#define G_PARTICLES_ON 0x4e2cf8u
#define G_FF_ON     0x4d4ae0u

static const double F32_08 = (double)0.8f, F32_02 = (double)0.2f;

#define R(i) D(ROT + (i))

/* 0x439880 */
void n2_point_vel(uint32_t car, double x, double y, double z, double out[3])
{
    double Rm[9], w0 = D(0x48), w1 = D(0x49), w2 = D(0x4a), ly, lx, lz, c0, c1, c2, t1, t2;
    int i;
    for (i = 0; i < 9; i++)
        Rm[i] = R(i);
    ly = F(F((((x * Rm[1]) + (z * Rm[7])) + (y * Rm[4])) * 0.8) * 0.1);
    lx = F((((z * Rm[6]) + (y * Rm[3])) + (x * Rm[0])) * 0.1);
    lz = F((((x * Rm[2]) + (z * Rm[8])) + (y * Rm[5])) * 0.1);
    c0 = F(ly * w2 + lz * w1);
    c1 = F(-(lx * w2) - lz * w0);
    c2 = F(ly * w0 - lx * w1);
    t1 = F(((c0 * Rm[3]) + (c1 * Rm[4])) + (c2 * Rm[5]));
    t2 = F(((c0 * Rm[6]) + (c1 * Rm[7])) + (c2 * Rm[8]));
    out[0] = F(D(VEL) - (((c1 * Rm[1]) + (c2 * Rm[2])) + (c0 * Rm[0])) * -0.5);
    out[1] = F(D(VEL + 1) - t1 * -0.5);
    out[2] = F(D(VEL + 2) - t2 * -0.5);
}

/* 0x4165e0 */
int n2_road_lane(double x, double y, double z, int idx)
{
    uint32_t base = n2_u32(ROAD_BASE);
    int n = n2_i32(ROAD_COUNT), k;
    uint32_t a = base + ROAD_SIZE * (uint32_t)idx;
    uint32_t b = base + ROAD_SIZE * (uint32_t)(idx + 1 < n ? idx + 1 : idx + 1 - n);
    double sa[3], sb[3], la, lb, qa[3], d[3], t;
    int64_t v;
    int32_t q;
    sa[0] = n2_f32(a + 0xc); sa[1] = n2_f32(a + 0x18); sa[2] = n2_f32(a + 0x24);
    sb[0] = n2_f32(b + 0xc); sb[1] = n2_f32(b + 0x18); sb[2] = n2_f32(b + 0x24);
    la = F(((x - n2_f32(a)) * sa[0] + (y - n2_f32(a + 4)) * sa[1]) + (z - n2_f32(a + 8)) * sa[2]);
    for (k = 0; k < 3; k++)
        qa[k] = F(la * sa[k] + n2_f32(a + 4u * k));
    lb = F(((x - n2_f32(b)) * sb[0] + (y - n2_f32(b + 4)) * sb[1]) + (z - n2_f32(b + 8)) * sb[2]);
    for (k = 0; k < 3; k++)
        d[k] = F((lb * sb[k] + n2_f32(b + 4u * k)) - qa[k]);
    t = F(n2_div(((z - qa[2]) * d[2] + (x - qa[0]) * d[0]) + (y - qa[1]) * d[1],
                 (d[0] * d[0] + d[1] * d[1]) + d[2] * d[2]));
    v = n2_ftol((1.0 - t) * la + t * lb);
    v = (int32_t)(uint32_t)(v > 0 ? v + 30 : v - 30);
    q = (int32_t)((v < 0 ? -v : v) / 60 * (v >= 0 ? 1 : -1));
    if (q < -2)
        q = -2;
    if (q > 2)
        q = 2;
    return q + 2;
}

/* 0x4149f0: Cramer's rule on the 3x4 double matrix at 0x4a7290 */
static int solve3(void)
{
    double g[12], m00, m01, m02, r0, m10, m11, m12, r1, m20, m21, m22, r2;
    double l40, l48, l38, l30, l20, l10, det, l28, l18, l8;
    int k;
    for (k = 0; k < 12; k++)
        g[k] = n2_f64(0x4a7290u + 8u * k);
    m00 = g[0]; m01 = g[1]; m02 = g[2]; r0 = g[3];
    m10 = g[4]; m11 = g[5]; m12 = g[6]; r1 = g[7];
    m20 = g[8]; m21 = g[9]; m22 = g[10]; r2 = g[11];
    l40 = m00 * m11; l48 = m20 * m01; l38 = m10 * m21;
    l30 = m00 * m12; l20 = m10 * m22; l10 = m20 * m02;
    det = (((((m12 * l48) + (m22 * l40)) + (m02 * l38)) - (m21 * l30)) - (m01 * l20)) - (m11 * l10);
    if (det == 0.0)
        return -1;
    l28 = m00 * r1; l18 = m10 * r2; l8 = m20 * r0;
    n2_put_f64(0x4a72f8, (((((((r0 * m11) * m22) + ((r1 * m21) * m02)) + ((r2 * m01) * m12))
                           - ((r0 * m12) * m21)) - ((r1 * m22) * m01)) - ((r2 * m02) * m11)) / det);
    n2_put_f64(0x4a7300, ((((((m12 * l8) + (m22 * l28)) + (m02 * l18)) - (r2 * l30)) - (r0 * l20))
                          - (r1 * l10)) / det);
    n2_put_f64(0x4a72f0, ((((((r1 * l48) + (r2 * l40)) + (r0 * l38)) - (m21 * l28)) - (m01 * l18))
                          - (m11 * l8)) / det);
    return 0;
}

static void clear_tri(void)
{
    n2_put_f64(0x4a72f8, 0.0);
    n2_put_f64(0x4a7300, 0.0);
    n2_put_f64(0x4a72f0, 0.0);
    n2_put_u32(G_TRI, 0);
}

/* vertex i of a polygon record: objects through the transformed vertex buffer, road directly */
static void obj_vert(uint32_t vbuf, uint32_t rec, int i, double v[3])
{
    uint32_t o = vbuf + 48u * n2_u16(rec + 12u * (uint32_t)i);
    v[0] = n2_f32(o + 4); v[1] = n2_f32(o + 8); v[2] = n2_f32(o + 0xc);
}

static void road_vert(uint32_t rv, uint32_t rec, int i, double v[3])
{
    uint32_t o = rv + 20u * n2_u16(rec + 12u * (uint32_t)i);
    v[0] = n2_f32(o); v[1] = n2_f32(o + 4); v[2] = n2_f32(o + 8);
}

static int edges_pass(int nv, uint32_t base, uint32_t rec, int road, const double a[3], const double d[3])
{
    double p[3], c[3], v[3], cross;
    int i, k;
    if (road) road_vert(base, rec, nv - 1, v); else obj_vert(base, rec, nv - 1, v);
    for (k = 0; k < 3; k++)
        p[k] = v[k] - a[k];
    for (i = 0; i < nv; i++) {
        if (road) road_vert(base, rec, i, v); else obj_vert(base, rec, i, v);
        for (k = 0; k < 3; k++)
            c[k] = v[k] - a[k];
        cross = ((((c[2] * p[1]) - (c[1] * p[2])) * d[0]) + (((c[0] * p[2]) - (c[2] * p[0])) * d[1]))
                + (((c[1] * p[0]) - (c[0] * p[1])) * d[2]);
        if (cross > 0.0)
            return 0;
        for (k = 0; k < 3; k++)
            p[k] = c[k];
    }
    return 1;
}

static int hit_plane(const double a[3], const double b[3], const double p[3], const double n[3], double *t)
{
    double da = ((a[2] - p[2]) * n[2] + (a[0] - p[0]) * n[0]) + (a[1] - p[1]) * n[1];
    double db = ((b[0] - p[0]) * n[0] + (b[1] - p[1]) * n[1]) + (b[2] - p[2]) * n[2];
    if (!(da >= 0.0) || db >= 0.0)
        return 0;
    *t = da / (da - db);
    return 1;
}

static void put_out(double out[3], double t, const double a[3], const double d[3])
{
    int k;
    for (k = 0; k < 3; k++)
        out[k] = F(t * d[k] + a[k]);
}

/* 0x414c80 */
int n2_terrain_ray(const double a[3], const double b[3], double out[3], int road, int mode)
{
    double d[3], fa[3], fb[3], t;
    uint32_t vbuf = n2_u32(OBJ_VBUF), rv, polys;
    int ci, ncont = n2_i32(CONTACT_COUNT), i0, i1, l0, l1, lane_lo, lane_hi, n, start, cnt, seg, k;
    d[0] = b[0] - a[0]; d[1] = b[1] - a[1]; d[2] = b[2] - a[2];

    for (ci = 0; ci < ncont; ci++) {
        uint32_t e = CONTACTS + CONTACT_SIZE * (uint32_t)ci, tr, vp, pp;
        int typ = n2_i16(e + 0x34), nvt, np, pi;
        double P[3], sc, M[9];
        if (typ < 0) {
            uint32_t car = n2_u16(e + 0x36);
            n2_put_u32(G_HIT_OBJ, car);
            typ = -typ;
            if (mode == 2)
                continue;
            if (mode != 0 && n2_f32(CARS + CAR_SIZE * car + 4 * 0xb) > 0.0)
                continue;
        } else {
            n2_put_u32(G_HIT_OBJ, 0xffffffffu);
        }
        P[0] = n2_f32(e); P[1] = n2_f32(e + 4); P[2] = n2_f32(e + 8);
        sc = n2_f32(e + 0xc);
        for (k = 0; k < 9; k++)
            M[k] = n2_f32(e + 0x10 + 4u * k);
        tr = MESHES + 28u * (uint32_t)typ;
        vp = n2_u32(tr + 0x10);
        nvt = n2_i32(tr);
        for (k = 0; k < nvt; k++) {
            uint32_t v = vp + 36u * k, o = vbuf + 48u * k;
            double sy = F(sc * n2_f32(v + 8)), sz = F(n2_f32(v + 0xc) * sc), sx = F(n2_f32(v + 4) * sc);
            n2_put_f32(o + 8, F((((sz * M[5]) + (sx * M[3])) + (sy * M[4])) + P[1]));
            n2_put_f32(o + 4, F((((sy * M[1]) + (sz * M[2])) + (M[0] * sx)) + P[0]));
            n2_put_f32(o + 0xc, F((((sy * M[7]) + (sz * M[8])) + (sx * M[6])) + P[2]));
        }
        pp = n2_u32(tr + 0x14);
        np = n2_i32(tr + 4);
        for (pi = 0; pi < np; pi++) {
            uint32_t q = pp + POLY_SIZE * (uint32_t)pi, rec;
            double n10 = n2_f32(q + 0x10), n14 = n2_f32(q + 0x14), n18 = n2_f32(q + 0x18), nn[3], v[3];
            int nv;
            nn[0] = ((n14 * M[1]) + (n18 * M[2])) + (M[0] * n10);
            nn[1] = ((n18 * M[5]) + (n10 * M[3])) + (n14 * M[4]);
            nn[2] = ((n14 * M[7]) + (n18 * M[8])) + (n10 * M[6]);
            n2_put_f32(G_HIT_NY, F(nn[1]));
            n2_put_f32(G_HIT_NX, F(nn[0]));
            n2_put_f32(G_HIT_NZ, F(nn[2]));
            if (((d[2] * nn[2]) + (d[0] * nn[0])) + (d[1] * nn[1]) >= 0.0)
                continue;
            nv = n2_i16(q + 2);
            rec = q + 0x1c;
            obj_vert(vbuf, rec, nv - 1, v);
            if (!hit_plane(a, b, v, nn, &t))
                continue;
            put_out(out, t, a, d);
            if (edges_pass(nv, vbuf, rec, 0, a, d)) {
                clear_tri();
                return 0;
            }
        }
    }

    for (k = 0; k < 3; k++) {
        fa[k] = F(a[k]);
        fb[k] = F(b[k]);
    }
    i0 = n2_road_segment((float)fa[0], (float)fa[1], (float)fa[2], road);
    i1 = n2_road_segment((float)fb[0], (float)fb[1], (float)fb[2], road);
    l0 = n2_road_lane(fa[0], fa[1], fa[2], i0);
    l1 = n2_road_lane(fb[0], fb[1], fb[2], i1);
    lane_lo = l0 < l1 ? l0 : l1;
    lane_hi = l0 < l1 ? l1 : l0;
    n = n2_i32(ROAD_COUNT);
    if (abs(i1 - i0) > (n >> 1)) {
        int mx = i0 > i1 ? i0 : i1, mn = i0 > i1 ? i1 : i0;
        start = mx;
        cnt = mn - mx + n + 1;
    } else {
        int mx = i0 > i1 ? i0 : i1, mn = i0 > i1 ? i1 : i0;
        start = mn;
        cnt = mx - mn + 1;
    }
    rv = n2_u32(ROAD_VERTS);
    polys = n2_u32(ROAD_POLYS);
    n2_put_u32(G_HIT_OBJ, 0xffffffffu);
    seg = start;
    for (;;) {
        uint32_t P = n2_u32(ROAD_BASE) + ROAD_SIZE * (uint32_t)seg;
        int lane;
        for (lane = lane_lo; lane <= lane_hi; lane++) {
            uint32_t lst = n2_u32(P + 0x50 + 4u * (uint32_t)lane);
            int kk, nl = n2_u16(lst);
            for (kk = 0; kk < nl; kk++) {
                int pi = n2_u16(lst + 2 + 2u * kk), nv, tri;
                uint32_t q = polys + POLY_SIZE * (uint32_t)pi, rec;
                double nn[3], v[3], v0[3], ra[3];
                nn[0] = n2_f32(q + 0x10); nn[1] = n2_f32(q + 0x14); nn[2] = n2_f32(q + 0x18);
                if (((d[2] * nn[2]) + (d[0] * nn[0])) + (d[1] * nn[1]) >= 0.0)
                    continue;
                nv = n2_i16(q + 4);
                rec = q + 0x1c;
                road_vert(rv, rec, nv - 1, v);
                if (!hit_plane(a, b, v, nn, &t))
                    continue;
                n2_put_f32(G_HIT_NX, nn[0]);
                n2_put_f32(G_HIT_NY, nn[1]);
                n2_put_f32(G_HIT_NZ, nn[2]);
                put_out(out, t, a, d);
                if (!edges_pass(nv, rv, rec, 1, a, d))
                    continue;
                if (mode == 0) {
                    clear_tri();
                    return pi;
                }
                road_vert(rv, rec, 0, v0);
                for (k = 0; k < 3; k++)
                    ra[k] = a[k] - v0[k];
                n2_put_u32(G_TRI, 0);
                for (tri = 0; tri < nv - 2; tri++) {
                    double v1[3], v2[3];
                    int j;
                    road_vert(rv, rec, tri + 1, v1);
                    road_vert(rv, rec, tri + 2, v2);
                    for (j = 0; j < 3; j++) {
                        uint32_t r = 0x4a7290u + 0x20u * j;
                        n2_put_f64(r, v1[j] - v0[j]);
                        n2_put_f64(r + 8, v2[j] - v0[j]);
                        n2_put_f64(r + 16, -d[j]);
                        n2_put_f64(r + 24, ra[j]);
                    }
                    if (solve3() == 0) {
                        double u = n2_f64(0x4a72f8), vv = n2_f64(0x4a7300), tt = n2_f64(0x4a72f0);
                        if (u >= 0.0 && vv >= 0.0 && !(vv + u > 1.0) && tt >= 0.0 && !(tt > 1.0)) {
                            put_out(out, tt, a, d);
                            return pi;
                        }
                    }
                    n2_put_u32(G_TRI, (uint32_t)(tri + 1));
                }
            }
        }
        seg = seg + 1 < n ? seg + 1 : seg + 1 - n;
        cnt -= 1;
        if (cnt <= 0)
            return -1;
    }
}

/* ------------------------------------------------------------ _contacts */
typedef struct {
    double x, y, z, reach;
    uint32_t obase;
    int opt2, cnt;
} cl_state;

static int try_obj(cl_state *st, int j, int need_opt, double limit)
{
    uint32_t o = st->obase + OBJ_SIZE * (uint32_t)j, ta, e;
    int t = n2_i16(o + 0x34);
    double dx, dy, dz, rs, rr, d2;
    if (t < 0)
        return 0;
    ta = OBJ_TYPES + 28u * (uint32_t)t;
    dx = F(n2_f32(o) - st->x); dy = F(n2_f32(o + 4) - st->y); dz = F(n2_f32(o + 8) - st->z);
    rs = F(n2_f32(ta) * n2_f32(o + 0xc));
    rr = F(st->reach + rs);
    d2 = F((dx * dx + dy * dy) + dz * dz);
    if (!(rr * rr > d2))
        return 0;
    e = CONTACTS + CONTACT_SIZE * (uint32_t)st->cnt;
    if (n2_i16(ta + 0x12) == 0) {
        n2_copy(e, o, CONTACT_SIZE);
    } else {
        if (need_opt && !(st->opt2 && rs > limit))
            return 0;
        n2_copy(e, o, 12);
        n2_copy(e + 0x10, CONTACT_TEMPLATE, 36);
        n2_copy(e + 0x34, CONTACT_TYPE, 2);
        n2_put_f32(e + 0xc, F(rs / 320.0));
    }
    st->cnt++;
    n2_put_u32(CONTACT_COUNT, (uint32_t)st->cnt);
    return st->cnt == CONTACT_MAX;
}

static double road_dist(uint32_t base, int i, double px, double pz)
{
    uint32_t p = base + ROAD_SIZE * (uint32_t)i;
    double dx = F(n2_f32(p) - px), dz = F(n2_f32(p + 8) - pz);
    return F(dx * dx + dz * dz);
}

void n2_contacts(uint32_t car, n2_c *c)
{
    uint32_t base = n2_u32(ROAD_BASE);
    int n = n2_i32(ROAD_COUNT), idx0 = I4(0x3b), best = -1, i, left, lo, hi, full = 0, j;
    double px = D(POS), pz = D(POS + 2), bd = road_dist(base, idx0, px, pz), d;
    cl_state st;
    (void)c;
    i = idx0; left = n;
    for (;;) {
        i = i + 1 < n ? i + 1 : 0;
        d = road_dist(base, i, px, pz);
        if (d < bd) { best = i; bd = d; }
        else if (left > 2) left = 2;
        left -= 1;
        if (left == 0)
            break;
    }
    i = idx0; left = n;
    for (;;) {
        i = i > 0 ? i - 1 : n - 1;
        d = road_dist(base, i, px, pz);
        if (d < bd) { best = i; bd = d; }
        else if (left > 2) left = 2;
        left -= 1;
        if (left == 0)
            break;
    }
    if (best < 0)
        best = idx0;
    SETU(0x3a, n2_i32(base + ROAD_SIZE * (uint32_t)i + 0x30));
    SETU(0x3b, n2_road_segment((float)px, S(POS + 1), (float)pz, best));
    lo = i - 5 >= 0 ? i - 5 : i - 5 + n;
    hi = i + 5 < n ? i + 5 : i + 5 - n;
    lo = n2_u16(base + ROAD_SIZE * (uint32_t)lo + 0x40);
    hi = n2_u16(base + ROAD_SIZE * (uint32_t)hi + 0x40);
    st.opt2 = (n2_u32(0x4d3e3c) & 2) != 0;
    st.cnt = 0;
    n2_put_u32(CONTACT_COUNT, 0);
    st.x = px; st.y = D(POS + 1); st.z = pz;
    st.reach = F(D(0xad) * 1.5);
    st.obase = n2_u32(OBJ_BASE);
    if (hi >= lo) {
        for (j = lo; j <= hi; j++)
            if (try_obj(&st, j, 1, 50.0)) { full = 1; break; }
    } else {
        int no = n2_i32(OBJ_COUNT);
        for (j = lo; j < no; j++)
            if (try_obj(&st, j, 1, 10.0)) { full = 1; break; }
        if (!full)
            for (j = 0; j <= hi; j++)
                if (try_obj(&st, j, 0, 0.0)) { full = 1; break; }
    }
    if (!full) {
        int me = I4(0), ncar = n2_i32(CAR_COUNT), k;
        double gdt = n2_f32(G_DT);
        for (j = 0; j < ncar; j++) {
            uint32_t q = CARS + CAR_SIZE * (uint32_t)j, e;
            double dx, dy, dz, rr, d2, rad, up[3];
            if (j == me)
                continue;
            dx = F(px - n2_f32(q + 4 * POS));
            dy = F(st.y - n2_f32(q + 4 * POS + 4));
            dz = F(pz - n2_f32(q + 4 * POS + 8));
            rr = F(n2_f32(q + 4 * 0xad) + D(0xad));
            d2 = F((dx * dx + dy * dy) + dz * dz);
            if (rr * rr < d2)
                continue;
            rad = n2_f32(q + 4 * WHEEL_RADIUS);
            for (k = 0; k < 3; k++)
                up[k] = n2_f32(q + 4u * (ROT + 1 + 3 * k));
            e = CONTACTS + CONTACT_SIZE * (uint32_t)st.cnt;
            if (j < me) {
                for (k = 0; k < 3; k++)
                    n2_put_f32(e + 4u * k, F(up[k] * rad + n2_f32(q + 4u * (POS + k))));
                n2_copy(e + 0x10, q + 4 * ROT, 36);
            } else {
                double rot[9], own[9], M[9];
                for (k = 0; k < 3; k++)
                    n2_put_f32(e + 4u * k, F((up[k] * rad + n2_f32(q + 4u * (POS + k)))
                                             - (n2_f32(q + 4u * (VEL + k)) * gdt) * -10.0));
                n2_rot_euler(F(gdt * D(0x48)), F(gdt * D(0x49)), F(gdt * D(0x4a)), rot);
                for (k = 0; k < 9; k++)
                    own[k] = R(k);
                n2_mat_mul(own, rot, M);
                for (k = 0; k < 9; k++)
                    n2_put_f32(e + 0x10 + 4u * k, M[k]);
            }
            n2_copy(e + 0xc, q + 4 * 0x24, 4);
            n2_put_i16(e + 0x34, (int16_t)-n2_i16(q + 0x6a));
            n2_put_i16(e + 0x36, n2_i16(q));
            st.cnt++;
            n2_put_u32(CONTACT_COUNT, (uint32_t)st.cnt);
            if (st.cnt == CONTACT_MAX)
                break;
        }
    }
}

/* ------------------------------------------------------------ sparks, impulses, damage */
/* 0x410f70 */
static void spawn_spark(double x, double y, double z, double vx, double vy, double vz, double a, double b)
{
    uint32_t p = 0;
    int i;
    float v[6];
    if (!n2_u32(G_PARTICLES_ON) || n2_i32(SPARK_COUNT) == SPARK_MAX)
        return;
    for (i = 0; i < SPARK_MAX; i++) {
        p = SPARKS + SPARK_SIZE * (uint32_t)i;
        if (n2_u16(p) == 0)
            break;
    }
    if (i == SPARK_MAX)
        return;
    n2_put_u32(SPARK_COUNT, n2_u32(SPARK_COUNT) + 1);
    n2_put_i16(p, 1);
    v[0] = (float)x; v[1] = (float)y; v[2] = (float)z; v[3] = (float)x; v[4] = (float)y; v[5] = (float)z;
    n2_wr(p + 4, v, 24);
    v[0] = (float)vx; v[1] = (float)vy; v[2] = (float)vz; v[3] = (float)a; v[4] = (float)b; v[5] = (float)b;
    n2_wr(p + 0x1c, v, 24);
}

static double rnd20(void) { return F((double)(n2_rand() % 20 - 10)); }

static void spark_ab(double *a, double *b)
{
    *a = F(F(F((double)(n2_rand() & 0x3f)) * 0.015) - -0.3);
    *b = F(F(F((double)(n2_rand() & 0x20)) * 0.01) - -0.2);
    if (*b > 0.5)
        *b = 0.5;
}

/* 0x434eaf..0x43512e */
static void sparks(const double hit[3], double tx, double ty, double tz, double tan, const double n[3])
{
    double bx = -tx * 0.1, by = -ty * 0.1, bz = -tz * 0.1;
    int i;
    for (i = 0; i < 12; i++) {
        double sx = F(bx - (rnd20() * tan) * -0.01);
        double sy = F(by - (rnd20() * tan) * -0.01);
        double sz = F(bz - (rnd20() * tan) * -0.01);
        double d = F(((sx * n[0]) + (sy * n[1])) + (sz * n[2])), a, b;
        if (d < 0.0) {
            sx = F(sx - d * n[0]);
            sy = F(sy - d * n[1]);
            sz = F(sz - d * n[2]);
        }
        sx = F(sx - (tan * n[0]) * -0.05);
        sy = F(sy - (tan * n[1]) * -0.05);
        sz = F(sz - (tan * n[2]) * -0.05);
        spark_ab(&a, &b);
        spawn_spark(hit[0], hit[1], hit[2], sx, sy, sz, a, b);
    }
}

/* 0x439a30 */
void n2_car_impulse(uint32_t car, double wx, double wy, double wz, double fx, double fy, double fz)
{
    int32_t ci = I4(0);
    double mag = F(sqrt(((fx * fx) + (fy * fy)) + (fz * fz))), Rm[9], k, n2, ln, t, px, py, pz, tx, ty, tz, a, b;
    int i;
    if (mag > 4.0) {
        static const int idx[5] = {0x145, 0x14c, 0x147, 0x146, 0x14d}, mod[5] = {30, 50, 10, 10, 40};
        int armour = n2_i16(0x4c5b7eu + (uint32_t)ci * DRIVER);
        double v = F((mag * mag) / 100.0), h = F((double)armour * 0.2), dmg = F(v * 0.003);
        h = F(h - -1.0);
        dmg = F(dmg / h);
        SET(0x149, dmg + D(0x149));
        for (i = 0; i < 5; i++) {
            double r = F((double)(n2_rand() % mod[i]) * 0.01);
            SET(idx[i], (dmg * r) + D(idx[i]));
        }
    }
    for (i = 0; i < 9; i++)
        Rm[i] = R(i);
    k = F((((wz * Rm[7]) + (wy * Rm[4])) + (wx * Rm[1])) * 0.8);
    wx = F(wx - k * Rm[1]); wy = F(wy - k * Rm[4]); wz = F(wz - k * Rm[7]);
    n2 = F(((wx * wx) + (wy * wy)) + (wz * wz));
    ln = F(sqrt(n2));
    t = F(n2_div(((fy * wy) + (fx * wx)) + (fz * wz), n2));
    px = F(fx - t * wx); py = F(fy - t * wy); pz = F(fz - t * wz);
    wx = F(wx * 0.1); wy = F(wy * 0.1); wz = F(wz * 0.1);
    px = F(px * F32_02); py = F(py * F32_02); pz = F(pz * F32_02);
    fx = F(fx - px); fy = F(fy - py); fz = F(fz - pz);
    SET(VEL, fx + D(VEL));
    SET(VEL + 1, fy + D(VEL + 1));
    SET(VEL + 2, fz + D(VEL + 2));
    if (n2_u32(G_FF_ON) && ci == n2_i32(0x4ab8c0)) {
        double val[2];
        int fi[2] = {0xab, 0xac};
        val[0] = F((((fx * Rm[0]) + (Rm[3] * fy)) + (Rm[6] * fz)) / -30.0);
        val[1] = F((((Rm[8] * fz) + (Rm[2] * fx)) + (Rm[5] * fy)) / 30.0);
        for (i = 0; i < 2; i++) {
            double v = val[i], old;
            v = (-1.0 > v) ? -1.0 : v;
            v = (1.0 < v) ? 1.0 : v;
            old = D(fi[i]);
            if ((v > 0.0 && v > old) || (!(v > 0.0) && v < old))
                SET(fi[i], v);
        }
    }
    tx = F(pz * wy - py * wz);
    ty = F(px * wz - pz * wx);
    tz = F(py * wx - px * wy);
    a = F(((tx * Rm[1]) + (ty * Rm[4])) + (tz * Rm[7]));
    b = F(((Rm[8] * tz) + (Rm[2] * tx)) + Rm[5] * ty);
    ln = F(ln * 0.1);
    SET(0x49, n2_div(a, ln) + D(0x49));
    SET(0x4a, D(0x4a) - n2_div(b, ln));
    SET(0x48, n2_div(((tx * Rm[0]) + (Rm[6] * tz)) + (Rm[3] * ty), ln) + D(0x48));
}

/* 0x42da80 */
void n2_mesh_normals(uint32_t verts, int nverts, uint32_t polys, int npolys)
{
    int p, i, j, k;
    static const uint8_t z12[12] = {0};
    if (npolys == 0)
        return;
    for (p = 0; p < npolys; p++) {
        uint32_t q = polys + 76u * p, a, b, cv;
        double ax, ay, az, bx, by, bz, cx, cy, cz, ex, ey, ez, dx, dy, dz, nx, ny, nz, ln;
        a = verts + 36u * n2_u16(q + 0x1c);
        b = verts + 36u * n2_u16(q + 0x1c + 12);
        cv = verts + 36u * n2_u16(q + 0x1c + 24);
        ax = n2_f32(a + 4); ay = n2_f32(a + 8); az = n2_f32(a + 0xc);
        bx = n2_f32(b + 4); by = n2_f32(b + 8); bz = n2_f32(b + 0xc);
        cx = n2_f32(cv + 4); cy = n2_f32(cv + 8); cz = n2_f32(cv + 0xc);
        ex = F(cx - bx); ey = F(cy - by); ez = F(cz - bz);
        dx = F(bx - ax); dy = F(by - ay); dz = F(bz - az);
        nx = F(dy * ez - dz * ey);
        ny = F(dz * ex - dx * ez);
        nz = F(dx * ey - dy * ex);
        ln = F(sqrt(((nx * nx) + (ny * ny)) + (nz * nz)));
        n2_put_f32(q + 0x10, F(n2_div(nx, ln)));
        n2_put_f32(q + 0x14, F(n2_div(ny, ln)));
        n2_put_f32(q + 0x18, F(n2_div(nz, ln)));
    }
    for (i = 0; i < nverts; i++) {
        n2_put_i16(verts + 36u * i, 0);
        n2_wr(verts + 36u * i + 0x10, z12, 12);
    }
    for (p = 0; p < npolys; p++) {
        uint32_t q = polys + 76u * p;
        double n[3];
        int nk;
        if (!(n2_u16(q) & 0x100))
            continue;
        n[0] = n2_f32(q + 0x10); n[1] = n2_f32(q + 0x14); n[2] = n2_f32(q + 0x18);
        nk = n2_i16(q + 2);
        for (k = 0; k < nk; k++) {
            uint32_t v = verts + 36u * n2_u16(q + 0x1c + 12u * k);
            n2_put_i16(v, 1);
            for (j = 0; j < 3; j++)
                n2_put_f32(v + 0x10 + 4u * j, F(n[j] + n2_f32(v + 0x10 + 4u * j)));
        }
    }
    for (i = 0; i < nverts; i++) {
        uint32_t v = verts + 36u * i;
        double n[3], ln;
        if (n2_u16(v) == 0)
            continue;
        for (j = 0; j < 3; j++)
            n[j] = n2_f32(v + 0x10 + 4u * j);
        ln = F(sqrt(((n[0] * n[0]) + (n[1] * n[1])) + (n[2] * n[2])));
        if (ln == 0.0 || ln != ln) {
            n[0] = 0.0; n[1] = -1.0; n[2] = 0.0;
        } else {
            for (j = 0; j < 3; j++)
                n[j] = F(n[j] / ln);
        }
        for (j = 0; j < 3; j++)
            n2_put_f32(v + 0x10 + 4u * j, n[j]);
    }
}

static double dent(double dist, double dd, double cut, double behind)
{
    double a = F(1.0 - dist / cut);
    if (a < 0.0)
        a = 0.0;
    else if (dd > 0.0)
        a = F(sqrt(a) * 0.3 - dd * -0.7);
    else
        a = 1.0;
    if (behind > 0.0)
        a = F(a * 0.25);
    return a;
}

/* 0x427b80 */
void n2_car_damage(uint32_t car, double wx, double wy, double wz, double fx, double fy, double fz)
{
    double mag, k, Rm[9], ly, lz, lx, gy, gz, gx, cut, nly, ly2;
    int i, ti, w;
    int types[2];
    if (!(n2_u32(0x4d3e3c) & 0x800000))
        return;
    mag = F(sqrt(((fx * fx) + (fy * fy)) + (fz * fz)));
    if (mag <= 11.0)
        return;
    fx = F(fx / mag); fy = F(fy / mag); fz = F(fz / mag);
    k = F(sqrt(mag));
    if (k > 10.0)
        k = 10.0;
    for (i = 0; i < 9; i++)
        Rm[i] = R(i);
    ly = F(((wx * Rm[1]) + (wy * Rm[4])) + (wz * Rm[7]));
    lz = F(((wz * Rm[8]) + (wx * Rm[2])) + (wy * Rm[5]));
    lx = F(((wz * Rm[6]) + (wy * Rm[3])) + (Rm[0] * wx));
    gy = F(((fz * Rm[7]) + (fx * Rm[1])) + (fy * Rm[4]));
    gz = F(((fz * Rm[8]) + (fx * Rm[2])) + (fy * Rm[5]));
    gx = F(((fz * Rm[6]) + (fy * Rm[3])) + (Rm[0] * fx));
    cut = 5.0 - k * -0.7;
    types[0] = G16(0x2f);
    types[1] = G16(0x30);
    for (ti = 0; ti < 2; ti++) {
        uint32_t rec = MESHES + 28u * (uint32_t)types[ti], verts = n2_u32(rec + 0x10);
        int n = n2_i32(rec);
        for (i = 0; i < n; i++) {
            uint32_t v = verts + 36u * i + 4;
            double vx = n2_f32(v), vy = n2_f32(v + 4), vz = n2_f32(v + 8), dx, dy, dz, dist, dd, a;
            double ux, uy, uz, r, d, acc;
            dx = F(vx - lx); dy = F(vy - ly); dz = F(vz - lz);
            dist = F(sqrt(((dx * dx) + (dy * dy)) + (dz * dz)));
            dd = F(((dx * gx) + (dy * gy)) + (dz * gz));
            a = dent(dist, dd, cut, ((vy * gy) + (vx * gx)) + (vz * gz));
            if (!(a > 0.0))
                continue;
            ux = F(n2_div(dx, dist) + gx);
            uy = F(n2_div(dy, dist) + gy);
            uz = F(n2_div(dz, dist) + gz);
            ux = F(ux - (F((double)(n2_rand() & 0x1f)) - 16.0) * -0.01);
            uy = F(uy - (F((double)(n2_rand() & 0x1f)) - 16.0) * -0.01);
            r = F((double)(n2_rand() & 0x1f));
            d = F((k * a) * 0.03);
            acc = F(d + n2_f32(v + 0x18));
            uz = F(uz - (r - 16.0) * -0.01);
            if (acc > 1.5) {
                acc = F(acc - 1.5);
                d = F(d - acc);
            }
            acc = F(d + n2_f32(v + 0x18));
            n2_put_f32(v + 0x18, acc);
            acc = F(acc / 1.5);
            n2_put_f32(v, F(d * ux + vx));
            n2_put_f32(v + 4, F(d * uy + vy));
            n2_put_f32(v + 8, F(d * uz + vz));
            r = F((double)(n2_rand() & 0x55));
            n2_put_f32(v + 0x1c, F(1.0 - F((r * acc) * 0.01)));
        }
        n2_mesh_normals(verts, n, n2_u32(rec + 0x14), n2_i32(rec + 4));
    }
    nly = F(-ly);
    ly2 = F(nly * nly);
    nly = F(nly * gy);
    for (w = 0; w < 4; w++) {
        double px = D(HALF_TRACK), pz = D(w < 2 ? Z_FRONT : Z_REAR), dx, dz, dist, dd, a, d, r, v;
        if (!(w & 1))
            px = F(-px);
        dx = F(px - lx); dz = F(pz - lz);
        dist = F(sqrt(((dx * dx) + (dz * dz)) + ly2));
        dd = F(((dx * gx) + (dz * gz)) + nly);
        a = dent(dist, dd, cut, (px * gx) + (pz * gz));
        if (!(a > 0.0))
            continue;
        d = F((k * a) * 0.03);
        if (d > 1.0)
            d = 1.0;
        r = F((double)(n2_rand() % 400 - 200));
        d = F((r * d) * 0.001);
        v = F(d + D(0xa3 + w));
        if (v > 0.2)
            v = F32_02;
        if (v < -0.2)
            v = -F32_02;
        SET(0xa3 + w, v);
    }
}

/* 0x4391c0: car-car hit at world point H; o = the other car's record */
static void car_hit(uint32_t car, uint32_t o, const double H[3])
{
    double d[3], ln, n[3], pv[3], v1, v2, m1, m2, T, Dd, MS, dv1, dv2, i1[3], i2[3], mag, Sx, A, B, C, bx, by, bz;
    double rs[3], ro[3];
    int k;
    for (k = 0; k < 3; k++)
        d[k] = F(D(VEL + k) - n2_f32(o + 4u * (VEL + k)));
    ln = F(sqrt(((d[0] * d[0]) + (d[1] * d[1])) + (d[2] * d[2])));
    if (ln == 0.0) {
        n[0] = D(ROT + 2); n[1] = D(ROT + 5); n[2] = D(ROT + 8);
    } else {
        for (k = 0; k < 3; k++)
            n[k] = F(d[k] / ln);
    }
    n2_put_f32(G_CAR_HIT, H[0]);
    n2_put_f32(G_CAR_HIT + 4, H[2]);
    n2_put_f32(G_CAR_HIT + 0xc, H[1]);
    for (k = 0; k < 3; k++) {
        rs[k] = F(H[k] - D(POS + k));
        ro[k] = F(H[k] - n2_f32(o + 4u * (POS + k)));
    }
    n2_point_vel(car, rs[0], rs[1], rs[2], pv);
    v1 = F(((pv[1] * n[1]) + (pv[0] * n[0])) + (pv[2] * n[2]));
    n2_point_vel(o, ro[0], ro[1], ro[2], pv);
    m1 = D(0x5c);
    m2 = n2_f32(o + 4 * 0x5c);
    v2 = F(((pv[1] * n[1]) + (pv[0] * n[0])) + (pv[2] * n[2]));
    if (v1 <= v2)
        return;
    T = F(m2 * v2);
    Dd = F((v1 - v2) * F32_08);
    MS = F(m2 + m1);
    dv1 = F((((m1 * v1) + T) - m2 * Dd) / MS - v1);
    dv2 = F((((v1 + Dd) * m1) + T) / MS - v2);
    for (k = 0; k < 3; k++) {
        i1[k] = F(dv1 * n[k]);
        i2[k] = F(dv2 * n[k]);
    }
    n2_car_impulse(car, rs[0], rs[1], rs[2], i1[0], i1[1], i1[2]);
    n2_car_impulse(o, ro[0], ro[1], ro[2], i2[0], i2[1], i2[2]);
    n2_car_damage(car, rs[0], rs[1], rs[2], i1[0], i1[1], i1[2]);
    n2_car_damage(o, ro[0], ro[1], ro[2], i2[0], i2[1], i2[2]);
    mag = F(fabs(dv1 - dv2));
    if (mag <= 7.0) {
        n2_fx_car_hit(car, o, dv1, dv2);
        return;
    }
    Sx = F(((dv2 + dv1) + v2) + v1);
    A = F((n[0] * Sx) * 0.5); B = F((n[1] * Sx) * 0.5); C = F((n[2] * Sx) * 0.5);
    bx = -A * 0.1; by = -B * 0.1; bz = -C * 0.1;
    for (k = 0; k < 12; k++) {
        double sx = F(bx - (rnd20() * mag) * -0.01);
        double sy = F(by - (rnd20() * mag) * -0.01);
        double sz = F(bz - (rnd20() * mag) * -0.01);
        double a, b;
        spark_ab(&a, &b);
        spawn_spark(H[0], H[1], H[2], sx, sy, sz, a, b);
    }
    n2_fx_car_hit(car, o, dv1, dv2);
}

/* ------------------------------------------------------------ body points */
static void body_contact(uint32_t car, n2_c *c, const n2_ctx *ctx)
{
    double *cs = c->corr_sum, ln, k;
    int i, j;
    SETU(FLAGS, U(FLAGS) | 0x800);
    ln = F(sqrt(((cs[0] * cs[0]) + (cs[1] * cs[1])) + (cs[2] * cs[2])));
    if (ln > 0.0) {
        double best = 0.0;
        for (i = 0; i < 3; i++)
            cs[i] = F(cs[i] / ln);
        for (i = 0; i < 5; i++) {
            double *pc = c->pt_corr[i];
            double dpt = F(((pc[0] * cs[0]) + (pc[1] * cs[1])) + (pc[2] * cs[2]));
            if (dpt > best)
                best = dpt;
        }
        for (i = 0; i < 3; i++)
            SET(POS + i, cs[i] * best + D(POS + i));
    }
    k = F(1.0 / F((double)c->n_contacts));
    for (i = 0; i < 6; i++) {
        double Rm[9], px, py, pz, wx, wy, wz, Fv[3], *fr = c->pt_fric[i];
        for (j = 0; j < 9; j++)
            Rm[j] = R(j);
        px = D(POINTS - 1 + 3 * i); py = D(POINTS + 3 * i); pz = D(POINTS + 1 + 3 * i);
        py = F((py + D(WHEEL_RADIUS)) - -1.0);
        wx = F(((py * Rm[1]) + (pz * Rm[2])) + (px * Rm[0]));
        wy = F(((px * Rm[3]) + (pz * Rm[5])) + (py * Rm[4]));
        wz = F(((px * Rm[6]) + (py * Rm[7])) + (pz * Rm[8]));
        Fv[0] = F(fr[0] * k); Fv[1] = F(k * fr[1]); Fv[2] = F(fr[2] * k);
        n2_car_impulse(car, wx, wy, wz, Fv[0], Fv[1], Fv[2]);
        n2_car_damage(car, wx, wy, wz, Fv[0], Fv[1], Fv[2]);
    }
    if (c->n_contacts == 1) {
        double dt = ctx->dt;
        for (j = 0; j < 3; j++) {
            double v = D(0x48 + j);
            SET(0x48 + j, v - (((c->n_abs[j] * v) * dt) + ((c->n_abs[j] * v) * dt)));
        }
    }
    for (j = 0; j < 8; j++) {
        int cnt = c->car_hits[j];
        double cf;
        if (cnt <= 0)
            continue;
        cf = F((double)cnt);
        if (cf > 1.0)
            for (i = 0; i < 3; i++)
                c->car_hit_sum[j][i] = F(c->car_hit_sum[j][i] / cf);
        car_hit(car, CARS + CAR_SIZE * (uint32_t)j, c->car_hit_sum[j]);
    }
}

/* 0x434a59..0x435b8c */
void n2_points(uint32_t car, n2_c *c, const n2_ctx *ctx)
{
    double dt = ctx->dt, Rm[9];
    int i, k, me = I4(0);
    for (i = 0; i < 9; i++)
        Rm[i] = R(i);
    memset(c->car_hits, 0, sizeof c->car_hits);
    memset(c->car_hit_sum, 0, sizeof c->car_hit_sum);
    memset(c->n_abs, 0, sizeof c->n_abs);
    memset(c->corr_sum, 0, sizeof c->corr_sum);
    c->n_contacts = 0;
    for (i = 0; i < 6; i++) {
        double px = D(POINTS - 1 + 3 * i), py = D(POINTS + 3 * i), pz = D(POINTS + 1 + 3 * i);
        double wx, wy, wz, W[3], pv[3], rp, a[3], bpt[3], *out = c->pt_hit[i], nx, ny, nz, depth, cx, cy, cz;
        double vn, nvx, nvy, nvz, tx, ty, tz, tan, imp, rx, ry, rz, l0, l1, l2, inv, lim, fx, fy, fz;
        int r, j;
        py = F((py + D(WHEEL_RADIUS)) - -1.0);
        wx = F(((py * Rm[1]) + (pz * Rm[2])) + (px * Rm[0]));
        wy = F(((px * Rm[3]) + (pz * Rm[5])) + (py * Rm[4]));
        wz = F(((px * Rm[6]) + (py * Rm[7])) + (pz * Rm[8]));
        W[0] = F(wx + D(POS)); W[1] = F(wy + D(POS + 1)); W[2] = F(wz + D(POS + 2));
        for (k = 0; k < 3; k++)
            c->pt_world[i][k] = W[k];
        n2_point_vel(car, wx, wy, wz, pv);
        rp = F(D(WHEEL_RADIUS) - -1.0);
        a[0] = rp * Rm[1] + ctx->pos0[0];
        a[1] = rp * Rm[4] + ctx->pos0[1];
        a[2] = rp * Rm[7] + ctx->pos0[2];
        bpt[0] = wx + D(POS); bpt[1] = wy + D(POS + 1); bpt[2] = wz + D(POS + 2);
        out[0] = out[1] = out[2] = 0.0;
        r = n2_terrain_ray(a, bpt, out, I4(0x3b), 0);
        if (r < 0) {
            memset(c->pt_corr[i], 0, sizeof c->pt_corr[i]);
            memset(c->pt_fric[i], 0, sizeof c->pt_fric[i]);
            n2_put_u8(car + 0x284 + i, 0);
            continue;
        }
        nx = n2_f32(G_HIT_NX); nz = n2_f32(G_HIT_NZ); ny = n2_f32(G_HIT_NY);
        depth = F(((out[0] - W[0]) * nx + (out[2] - W[2]) * nz) + (out[1] - W[1]) * ny);
        cx = F(nx * depth); cy = F(ny * depth); cz = F(nz * depth);
        j = n2_i32(G_HIT_OBJ);
        if (j >= 0) {
            uint32_t q = CARS + CAR_SIZE * (uint32_t)j;
            SETU(FLAGS, U(FLAGS) | 0x4000);
            n2_put_u32(q + 4 * FLAGS, n2_u32(q + 4 * FLAGS) | 0x4000);
            if (S(0xb) != 0.0f || n2_f32(q + 4 * 0xb) != 0.0) {
                memset(c->pt_corr[i], 0, sizeof c->pt_corr[i]);
                memset(c->pt_fric[i], 0, sizeof c->pt_fric[i]);
                continue;
            }
            c->n_contacts += 1;
            c->corr_sum[0] = F(c->corr_sum[0] + cx);
            c->corr_sum[1] = F(c->corr_sum[1] + cy);
            c->corr_sum[2] = F(c->corr_sum[2] + cz);
            c->pt_corr[i][0] = cx; c->pt_corr[i][1] = cy; c->pt_corr[i][2] = cz;
            memset(c->pt_fric[i], 0, sizeof c->pt_fric[i]);
            if (j < 8) {
                c->car_hits[j] += 1;
                for (k = 0; k < 3; k++)
                    c->car_hit_sum[j][k] = F(out[k] + c->car_hit_sum[j][k]);
            }
            continue;
        }
        c->n_contacts += 1;
        c->pt_corr[i][0] = cx; c->pt_corr[i][1] = cy; c->pt_corr[i][2] = cz;
        c->corr_sum[0] = F(c->corr_sum[0] + cx);
        c->corr_sum[1] = F(c->corr_sum[1] + cy);
        c->corr_sum[2] = F(c->corr_sum[2] + cz);
        vn = F(((pv[1] * ny) + (pv[0] * nx)) + (pv[2] * nz));
        nvx = F(nx * vn); nvy = F(ny * vn); nvz = F(nz * vn);
        tx = F(pv[0] - nvx); ty = F(pv[1] - nvy); tz = F(pv[2] - nvz);
        tan = F(sqrt(((tx * tx) + (ty * ty)) + (tz * tz)));
        if (vn >= 0.0) {
            memset(c->pt_fric[i], 0, sizeof c->pt_fric[i]);
            n2_put_u8(car + 0x284 + i, 1);
            continue;
        }
        imp = F(-vn);
        if (tan > 7.0) {
            double nn[3];
            nn[0] = nx; nn[1] = ny; nn[2] = nz;
            sparks(out, tx, ty, tz, tan, nn);
        }
        rx = F(out[0] - D(POS)); ry = F(out[1] - D(POS + 1)); rz = F(out[2] - D(POS + 2));
        l0 = F(((ry * Rm[3]) + (rz * Rm[6])) + (rx * Rm[0]));
        l1 = F(((rz * Rm[7]) + (rx * Rm[1])) + (ry * Rm[4]));
        l2 = F(((rx * Rm[2]) + (ry * Rm[5])) + (rz * Rm[8]));
        inv = F(1.0 / sqrt(((l0 * l0) + (l1 * l1)) + (l2 * l2)));
        c->n_abs[0] = F(fabs(inv * l0));
        c->n_abs[1] = F(fabs(inv * l1));
        c->n_abs[2] = F(fabs(inv * l2));
        lim = F((imp * dt) * 20.0);
        fx = fy = fz = 0.0;
        if (i < 4) {
            if (tan > 0.0) {
                double dx = F(tx / tan), dy = F(ty / tan), dz = F(tz / tan);
                if (lim > tan)
                    lim = tan;
                fx = F(-(lim * dx)); fy = F(-(lim * dy)); fz = F(-(lim * dz));
            }
            fx = F(fx - nvx * 0.7); fy = F(fy - nvy * 0.7); fz = F(fz - nvz * 0.7);
        } else {
            if (tan > 0.0) {
                double dx = F(tx / tan), dy = F(ty / tan), dz = F(tz / tan);
                if (n2_div(tan, lim) < 0.8 || lim > tan)
                    lim = tan;
                fx = F(-(lim * dx)); fy = F(-(lim * dy)); fz = F(-(lim * dz));
            }
            fx = F(fx - nvx); fy = F(fy - nvy); fz = F(fz - nvz);
        }
        if (I4(0) == n2_i32(0x4af498) && n2_u8(car + 0x284 + i) == 0) {
            double mag = F(sqrt(((fx * fx) + (fy * fy)) + (fz * fz)));
            if (mag > 4.0) {
                double vol = F(F(mag - 4.5) / 10.0);
                n2_fx_impact(out, vol > 1.0 ? 1.0 : vol);
            }
        }
        c->pt_fric[i][0] = fx; c->pt_fric[i][1] = fy; c->pt_fric[i][2] = fz;
        n2_put_u8(car + 0x284 + i, 1);
    }
    if (c->n_contacts > 0)
        body_contact(car, c, ctx);
    else
        SETU(FLAGS, U(FLAGS) & ~0x800u);
}
