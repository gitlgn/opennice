/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - the two fired-shell pools: track objects of item slots 6 / 7
 * (0x446060, 0x4461e0, 0x446c50) and the slot 8 projectiles (0x445300,
 * 0x4454d0, 0x445ee0). C port of tools/items_pickups.py and tools/items_pool8.py.
 *
 * Same stack layout as the originals (cdecl, 32-bit arguments; floats are
 * 4 bytes). Pointers are engine addresses. Presentation and network calls go
 * through n2_fx (physics.h); the network functions (0x44c410, 0x44c460,
 * 0x44c490, 0x44c890, 0x44c910, 0x44bf30) are called where the original calls
 * them; message buffers are passed as 32-bit pointers to a local array.
 */
#ifndef N2_ITEMS_PICK_H
#define N2_ITEMS_PICK_H
#include "physics.h"

/* 0x446060: new track object at (x, y, z), velocity (vx, vy, vz) + 10 x the third
 * column of the 3x3 matrix at engine address mat. Returns 1, 0 when none is free. */
N2_API int  __cdecl n2_pickup_spawn(float x, float y, float z, float vx, float vy, float vz,
                                    int kind, int car, int road, uint32_t mat, int target);
/* 0x4461e0: per-frame update of all track objects */
N2_API void __cdecl n2_pickup_frame(void);
/* 0x446c50: steering + motion of the object at engine address e over dt */
N2_API void __cdecl n2_pickup_steer(uint32_t e, float dt);

/* 0x445300: new slot 8 projectile from the car record at car_ptr. Returns 1, 0 when full. */
N2_API int  __cdecl n2_pool8_spawn(uint32_t car_ptr);
/* 0x4454d0: per-frame update of all slot 8 projectiles */
N2_API void __cdecl n2_pool8_frame(void);
/* 0x445ee0: motion of the record at engine address e over dt */
N2_API void __cdecl n2_pool8_move(uint32_t e, float dt);

#endif
