/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - frame tail: dust / smoke particles, sparks and the player's target
 * lock (tail_fx.c, ported from tools/race.py dust_frame / spark_frame and
 * tools/tail_lock.py).
 *
 * cdecl, no arguments, like the originals; they work on engine memory only and
 * make no presentation calls.
 */
#ifndef N2_TAIL_FX_H
#define N2_TAIL_FX_H
#include "physics.h"

/* 0x411460: moves the live dust particles (256 x 0x30 at 0x49cc50, count
 * 0x4a3a7c) by the physics dt and frees the ones whose life ran out. */
N2_API void __cdecl n2_dust_frame(void);

/* 0x411020: moves the live sparks (256 x 0x34 at 0x499310, count 0x4a3a78),
 * keeps their previous position, frees the dead ones. */
N2_API void __cdecl n2_spark_frame(void);

/* 0x447d00: crosshair kind of the player's current item (0x4c42ac) and, for
 * lock-on items, the locked car (0x4c3190, -1 none) and its aim point (3 f32
 * at 0x4c4298). */
N2_API void __cdecl n2_target_lock(void);

#endif
