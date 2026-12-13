/* SPDX-License-Identifier: GPL-3.0-or-later
 * The fourth track of Austria lies in the original's archive, but in none of its lists, and is not finished.
 * This file finishes it while it is read: nothing of it is stored. docs/formats.md */
#pragma once
#include "data.h"
uint8_t *alps4_file(const char *name, size_t *size);     /* name: Austria4.* or its twin Rustria4.*; NULL = another file */
void alps4_ground(n2d_level *l);                         /* only to be seen: the land below and between the roads */
