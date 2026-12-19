/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - projectile / mine items (item slots 1, 2 and 5), C port of
 * tools/items_proj.py and tools/items_pool5.py.
 *
 * Presentation / network calls go through n2_fx (physics.h) at the original's
 * places; see items_proj.c.
 */
#ifndef N2_ITEMS_PROJ_H
#define N2_ITEMS_PROJ_H
#include "physics.h"

/* Slot 1 / 2 case of the item fire routine 0x442b50 (code 0x44361d..0x443a35)
 * for car index c (the car's +0x3da must be 1 or 2: 1 = kind 0 object,
 * otherwise kind 1). The caller keeps everything outside this case.
 * Returns 0 when the original's case leaves the whole fire routine early
 * (pool full, no free object, no ground below the car): nothing was changed
 * and the caller must skip its slot bookkeeping. Returns 1 when an object was
 * placed; then *in_use and *count are the flags of the case's tail: *in_use = 0
 * (the slot is NOT marked in use), *count = 1 (the slot's count goes down). */
N2_API int __cdecl n2_proj_fire(int c, int *in_use, int *count);

/* 0x413240: ages the 32-object pool at 0x4c3998 by the frame time and frees the
 * expired ones; release call of the network id: n2_fx(0x44c0b0, 2, {id, kind != 0}). */
N2_API void __cdecl n2_proj_frame(void);

/* 0x444c30: car (record address) drops a mine. Returns 0 (no free record /
 * no ground) or 1. */
N2_API int __cdecl n2_pool5_spawn(uint32_t car_ptr);

/* 0x444ef0: per-frame mine routine (frame tail, only when the live count is
 * not 0). */
N2_API void __cdecl n2_pool5_frame(void);

/* Not in this file's reach (static in phys_contact.c / phys_wheel.c): the main
 * session has to give these three external linkage (rename, drop `static`):
 *   0x439a30 car impulse, 0x427b80 car damage, 0x4145e0 re-orthonormalize.   */
void n2_car_impulse(uint32_t car, double wx, double wy, double wz, double fx, double fy, double fz);
void n2_car_damage(uint32_t car, double wx, double wy, double wz, double fx, double fy, double fz);
void n2_orthonormalize(double M[9]);

#endif
