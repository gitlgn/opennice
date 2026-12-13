/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - open reimplementation of N.I.C.E. 2
 * What grows beside the road, and the fine surface of the ground. Nothing here comes from the game's files. */
#ifndef N2_NATURE_H
#define N2_NATURE_H
#include "data.h"
#include "draw.h"
int  nature_rock(const char *texture);                   /* rock, wall or concrete by its name */
float nature_sways(const char *plant);                   /* 0 = stands still: cacti; cows are in the list of plants, too */
void nature_spice(n2d_level *l, const char *track);      /* figures and plants that lie unused in the original's archives stand in for some of their like */
void nature_load(const n2d_level *l, const char *track); /* grass for the whole track; forgets the one before */
void nature_free(void);
void nature_draw(const draw_view *v, int dense);
#endif
