/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - items (option 0x40), part: the item fire routine 0x442b50 and the
 * effect object mover 0x447210 (ported from tools/race.py item_fire and
 * tools/items_fxobj.py fxobj_frame).
 *
 * Calls into the game's sound, replay and network code go through n2_fx with
 * the original's arguments: 0x44bf30 (network object, returns a handle, 0 when
 * offline) is called at every place the original calls it, 0x44c910 (message)
 * only when G_NET_HOST != 0. In the test build the message words (+4, +8, +0xc,
 * +0x10 as dwords, unwritten bytes 0) are logged as a pseudo call 0xfffff003 first
 * and the pointer argument is 0. The HUD message 0x422f20 is done as the memory
 * writes it makes (4.0 s, text pointer), as race_ai.c does.
 */
#ifndef N2_ITEMS_FIRE_H
#define N2_ITEMS_FIRE_H
#include "physics.h"
#include "items_fx.h"
#include "items_proj.h"
#include "items_pick.h"

/* 0x442b50: car `car` (index) fires its current item slot (+0x3da) */
N2_API void __cdecl n2_item_fire(int car);

/* 0x447210: moves every effect object and handles what it hits */
N2_API void __cdecl n2_fxobj_frame(void);

/* called from here: n2_proj_fire, n2_pool5_spawn (items_proj.h), n2_pool8_spawn,
 * n2_pickup_spawn (items_pick.h) */

#endif
