/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - the player's controls 0x428340 (controls.c): input poll, steering
 * with the three assist modes, gears, launch control, handbrake, horn, items,
 * reset onto the road, auto-reverse option, throttle / brake and the driving-aid
 * setting.
 *
 * cdecl, one argument: the car record address, like the original (called from
 * the driver loop for the player's car instead of the driver AI 0x429570).
 */
#ifndef N2_CONTROLS_H
#define N2_CONTROLS_H
#include "physics.h"

N2_API void __cdecl n2_player_controls(uint32_t car);   /* 0x428340 */

#endif
