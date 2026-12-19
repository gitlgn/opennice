/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - race logic and driver AI between two physics steps (race_ai.c),
 * ported from tools/race.py. Each routine takes what the original takes (car
 * pointer or nothing) and works on engine memory like the original.
 */
#ifndef N2_RACE_H
#define N2_RACE_H
#include "physics.h"

N2_API void __cdecl n2_driver_ai(uint32_t car);       /* 0x429570 */
N2_API void __cdecl n2_lap_update(uint32_t car);      /* 0x426ee0 */
N2_API void __cdecl n2_ranking(void);                 /* 0x427520 */
N2_API void __cdecl n2_pit_stop(uint32_t car);        /* 0x4290f0 */
N2_API void __cdecl n2_slipstream(void);              /* 0x43a060 */
N2_API void __cdecl n2_road_extents(void);            /* 0x428ee0 */
N2_API double __cdecl n2_road_offset(double x, double y, double z, int idx);   /* 0x4167f0 */

/* pi/2 - acos(h) as the original computes it at 0x42b344 / 0x42b3c0: the CRT acos
 * 0x45c894 leaves a 64-bit-mantissa result on the x87 stack, fsubr qword rounds
 * the difference to 53 bits. Hook: the game's acos and that fsubr (open2h.c);
 * test build: a callback into the Python port's exact version (n2test.c). */
double n2_acos_sub(double h);

#endif
