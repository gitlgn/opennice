/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - car physics step 0x431a80 (C port of tools/physics.py).
 *
 * The car is the engine's 0x778-byte record at engine address `car`; S(i) etc.
 * index it in 4-byte slots like physics.py's float32 array s.
 *
 * Types follow the Python port exactly: a numpy float32 value (s[i] without
 * float()) is a C float, a Python float is a C double. numpy 2 (NEP 50) does
 * float32 OP Python-float in float32, so where the Python port mixes them the
 * Python float is cast to float here (literals get an f suffix).
 */
#ifndef N2PHYSICS_H
#define N2PHYSICS_H
#include "n2mem.h"
#include "road.h"

#define CARS        0x4ab8d8u
#define CAR_SIZE    0x778u
#define CAR_COUNT   0x4ab8d0u
#define G_DT        0x4d404cu
#define SEED        0x46e384u
#define DRIVER      372u

/* state slots (physics.py) */
#define FLAGS       0x2a
#define POS         0x2b
#define POS_PREV    0x2e
#define ROT_PREV    0x31
#define ROT         0x3c
#define VEL         0x45
#define HALF_TRACK  0x4e
#define Z_FRONT     0x50
#define Z_REAR      0x53
#define WHEEL_RADIUS 0x63
#define DRAG_FACTOR 0x94
#define DRAG        0x93
#define CORNER      0xb1
#define POINTS      0x115
#define GEAR        0x88
#define GEAR_MAX    0x88
#define RPM         0x89
#define AUTO_RPM    0x8a
#define RPM_MAX     0x8f
#define CLUTCH      0x91
#define TORQUE_OUT  0x92
#define SHIFT_SLIP  0x9d
#define THROTTLE    0x9e
#define SHIFT_TIMER 0x9f
#define TORQUE      0x70
#define RATIO       0x81
#define WHEEL       0x69
#define SPIN        0xc1

/* car record access; `car` is the engine address of the record */
#define S(i)        ((float)n2_f32(car + 4u * (unsigned)(i)))
#define D(i)        n2_f32(car + 4u * (unsigned)(i))
#define SET(i, v)   n2_put_f32(car + 4u * (unsigned)(i), (double)(v))
#define U(i)        n2_u32(car + 4u * (unsigned)(i))
#define SETU(i, v)  n2_put_u32(car + 4u * (unsigned)(i), (uint32_t)(v))
#define I4(i)       n2_i32(car + 4u * (unsigned)(i))
#define G16(k)      n2_i16(car + 2u * (unsigned)(k))
#define SETG16(k, v) n2_put_i16(car + 2u * (unsigned)(k), (int16_t)(v))
#define CPY(dst, src, n) n2_copy(car + 4u * (unsigned)(dst), car + 4u * (unsigned)(src), 4u * (unsigned)(n))

typedef struct n2_ctx {        /* physics.StepCtx */
    double dt, y_last, acc;
    uint32_t flags0;
    double pos0[3], vel0[3], corners[4][3];
    double l6c, lc4, k0;
} n2_ctx;

typedef struct n2_c {          /* the namespace `c` of physics.step_end */
    double acc, inv_r, k, lbc, l6c, lc4;
    double fwd[3], wheel_rot[9];
    double pt_world[6][3], pt_hit[6][3], pt_corr[6][3], pt_fric[6][3];
    int car_hits[8];
    double car_hit_sum[8][3];
    double n_abs[3], corr_sum[3];
    int n_contacts, n_surf;
    double wheel_hit[4][3], wheel_mount[4][3];
    double susp_rate[4], wheel_base[4][3], wheel_force[4][3];
} n2_c;

/* Effects outside the physics state (sound, force feedback, replay recorder,
 * network messages, skid marks to the renderer), made where the original makes
 * them (phys_fx.c). Each ends in n2_fx: a call of the game's function fn with
 * n 32-bit arguments in the original's order. The hook DLL calls the game; the
 * test build logs the calls so they can be compared with the original. */
uint32_t n2_fx(uint32_t fn, int n, const uint32_t *a);
void n2_fx_impact(const double pos[3], double vol);
void n2_fx_car_hit(uint32_t car, uint32_t o, double dv1, double dv2);
void n2_fx_item_hit(uint32_t car, int w, const double pos[3]);
void n2_fx_item_effect(uint32_t v);
void n2_fx_skid(int slot);
void n2_fx_particle(uint32_t p);
void n2_fx_force_feedback(double x, double y, double lc4);

/* helpers shared by the physics files */
int n2_rand(void);
double n2_div(double a, double b);
int32_t n2_ftol(double x);
void n2_rot_euler(double a, double b, double c, double out[9]);
void n2_mat_mul(const double A[9], const double B[9], double out[9]);
void n2_point_vel(uint32_t car, double x, double y, double z, double out[3]);
int n2_road_lane(double x, double y, double z, int idx);             /* 0x4165e0 */
void n2_mesh_normals(uint32_t verts, int nverts, uint32_t polys, int npolys);   /* 0x42da80 */
int n2_terrain_ray(const double a[3], const double b[3], double out[3], int road, int mode);
void n2_spawn_particle(double x, double y, double z, double vx, double vy, double vz,
                       double size, double life, int color);

void n2_contacts(uint32_t car, n2_c *c);
void n2_points(uint32_t car, n2_c *c, const n2_ctx *ctx);
void n2_wheels(uint32_t car, n2_c *c, const n2_ctx *ctx);
void n2_suspension(uint32_t car, n2_c *c, const n2_ctx *ctx);
void n2_body_from_wheels(uint32_t car, n2_c *c, const n2_ctx *ctx);
void n2_spring_lengths(uint32_t car, n2_c *c);
void n2_skids(uint32_t car, n2_c *c);
void n2_dust(uint32_t car, n2_c *c, const n2_ctx *ctx);
void n2_wheel_spin(uint32_t car, n2_c *c, const n2_ctx *ctx);
void n2_step_tail(uint32_t car, n2_c *c, const n2_ctx *ctx);

N2_API void __cdecl n2_grid_place(uint32_t car, int idx);
N2_API double __cdecl n2_substep(uint32_t car, float dt, double acc, double *y_last);
N2_API void __cdecl n2_step_end(uint32_t car, const n2_ctx *ctx);
N2_API void __cdecl n2_physics_step(uint32_t car, float dt);

#endif
