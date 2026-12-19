/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - the three small object pools the frame tail moves, and the
 * segment-against-mesh test (items_fx.c, ported from tools/items_fxpool.py).
 *
 * All routines take what the original takes (cdecl, 32-bit stack arguments;
 * float arguments are 4-byte floats, doubles are 8-byte) and work on engine
 * memory like the original. Presentation calls go through n2_fx (physics.h).
 */
#ifndef N2_ITEMS_FX_H
#define N2_ITEMS_FX_H
#include "physics.h"

/* Pool A (spin objects), 0x413690 / 0x413840.
 * n2_spawn_fx: car_ptr = address of a car record (only its first i16 is read).
 * Returns 1, or 0 when the pool is full. Uses n2_rand four times. */
N2_API int  __cdecl n2_spawn_fx(uint32_t car_ptr);          /* 0x413690 */
N2_API void __cdecl n2_fx_frame(void);                      /* 0x413840 */

/* Pool B (car-relative markers), 0x4133c0 / 0x413350.
 * n2_spawn_mark(x, y, z, car, net): marker at (x, y + 1, z); car >= 0: stored
 * relative to that car, car < 0: world position. net != 0 and G_NET_HOST != 0
 * sends a packet through n2_fx(0x44c060). No-op when the pool is full. */
N2_API void __cdecl n2_spawn_mark(float x, float y, float z, int car, int net);   /* 0x4133c0 */
N2_API void __cdecl n2_mark_frame(void);                    /* 0x413350 */

/* Pool C (sound points), 0x4134e0 / 0x413620.
 * n2_spawn_boom(x, y, z, size, net): starts sound 0xe at the point (n2_fx
 * 0x452580 / 0x452b70 / 0x4527b0 / 0x452800 / 0x43b610), network packet as above. */
N2_API void __cdecl n2_spawn_boom(float x, float y, float z, float size, int net); /* 0x4134e0 */
N2_API void __cdecl n2_boom_frame(void);                    /* 0x413620 */

/* 0x415c50: segment a -> b against the mesh of type typ placed at pos with the
 * row-major 3x3 f32 matrix at engine address mat and the uniform scale.
 * Original stack layout: a (3 doubles), b (3 doubles), out (float*), typ (int),
 * pos (3 doubles), mat (float*), scale (double). On a hit writes the hit point
 * (3 f32) to engine address out and returns 0, else returns -1. Side effects
 * like the original: the transformed vertices go to the vertex buffer (pointer
 * at 0x485710) and every polygon's world normal to 0x4a7310/18/14; the solver
 * scratch 0x4a7290.. is used. Always cdecl; `out` and `mat` are engine addresses. */
N2_API int __cdecl n2_mesh_ray(double ax, double ay, double az, double bx, double by, double bz,
                               uint32_t out, int typ, double px, double py, double pz,
                               uint32_t mat, double scale);

/* The same with arrays, for callers in C. */
int n2_mesh_ray_v(const double a[3], const double b[3], uint32_t out, int typ,
                  const double pos[3], uint32_t mat, double scale);

#endif
