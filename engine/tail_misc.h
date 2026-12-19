/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - small routines of the race frame's tail (tail_misc.c), ported
 * from tools/tail_412a70.py.
 */
#ifndef N2_TAIL_MISC_H
#define N2_TAIL_MISC_H
#include "physics.h"

/* 0x412a70: rain / snow particles. 0x485724 = 0 none (returns), 1 rain, 2 snow.
 * Writes the particle-box matrix 0x4a3a50, seeds the 256 particles at 0x49fc50
 * on the first call (0x499308 == 0, uses n2_rand 4x per particle) and moves
 * them each call (n2_rand 2x per respawn). No presentation calls. */
N2_API void __cdecl n2_precip_frame(void);

#endif
