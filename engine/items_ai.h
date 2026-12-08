/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - computer drivers' item use, item hand-out, the per-frame item
 * routine and the effect object spawner (items_ai.c, ported from tools/race.py).
 */
#ifndef N2_ITEMS_AI_H
#define N2_ITEMS_AI_H
#include "physics.h"
#include "items_fire.h"

/* 0x42c0f0: a computer driver's item use; car = the car record's address */
N2_API void __cdecl n2_ai_items(uint32_t car);
/* 0x44a1d0: empty driver d's item slots and fill them when the items option is on */
N2_API void __cdecl n2_give_items(int d);
/* 0x443fa0: the items' per-frame routine (all cars) */
N2_API void __cdecl n2_item_frame(void);
/* 0x443ef0: car c uses up its current item (an active machine gun / mine stops) */
N2_API void __cdecl n2_item_use(int c);
/* 0x447050: new effect object; mat = address of the car's 3x3 matrix (car + 0xf0) */
N2_API void __cdecl n2_effect_spawn(float x, float y, float z, float dx, float dy, float dz,
                                    int kind, int car, int road, uint32_t mat);

#endif
