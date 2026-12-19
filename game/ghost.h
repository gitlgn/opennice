/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - open reimplementation of N.I.C.E. 2
 * Ghosts: the best drive of each car over one lap or over a number of laps, kept as replay files (ghosts\*.n2r). */
#ifndef N2_GHOST_H
#define N2_GHOST_H
#include "data.h"
/* level: with R for the first letter on a reversed track, -m behind it on a mirrored one; laps 0 = the single lap; car NULL = the best of all cars.
 * The time in ms or 0; path (300 bytes) may be NULL */
int ghost_find(const char *home, const char *level, int laps, const char *car, char *path);
n2d_replay *ghost_cut(const n2d_replay *r, int from, int to, int ms);          /* car 0 in these frames, the time as its name */
int ghost_save(const char *home, int laps, const n2d_replay *g);
n2d_replay *ghost_load(const char *path);
#endif
